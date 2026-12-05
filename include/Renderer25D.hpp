#pragma once

#include "Item.hpp"
#include "Room.hpp"
#include "Types.hpp"

#include <SDL3/SDL_render.h>

#include <cstdint>
#include <string>
#include <vector>

namespace hackathon {

class AssetManager;
class Enemy;
class Player;

struct MeleeSlashVfx {
    Vec2 originWorld{};
    float angleRadians = 0.0f;
    float range = 76.0f;
    float timer = 0.0f;
    float duration = 0.16f;
};

struct BulletTracerVfx {
    Vec2 startWorld{};
    Vec2 endWorld{};
    float timer = 0.0f;
    float duration = 0.14f;
};

struct NoiseRingVfx {
    Vec2 originWorld{};
    float maxRadius = 560.0f;
    float timer = 0.0f;
    float duration = 0.65f;
};

struct SixthSensePulseVfx {
    Vec2 targetWorld{};
    float maxRadius = 44.0f;
    float timer = 0.0f;
    float duration = 1.15f;
};

struct SceneOverlayState {
    const std::vector<MeleeSlashVfx>* meleeSlashes = nullptr;
    const std::vector<BulletTracerVfx>* bulletTracers = nullptr;
    const std::vector<NoiseRingVfx>* noiseRings = nullptr;
    const std::vector<SixthSensePulseVfx>* sixthSensePulses = nullptr;
    std::string interactionPrompt;
    std::string statusMessage;
    float statusAlpha = 0.0f;
    float transitionFadeAlpha = 0.0f;
    bool hideReticle = false;
};

class Renderer25D {
public:
    Renderer25D() = default;
    ~Renderer25D();

    Renderer25D(const Renderer25D&) = delete;
    Renderer25D& operator=(const Renderer25D&) = delete;

    bool init(SDL_Renderer* renderer);
    void shutdown();

    void snapCamera(Vec2 worldPos);
    void updateCamera(Vec2 playerWorldPos, Vec2 mouseScreenPos, float deltaSeconds);

    [[nodiscard]] Vec2 worldToScreen(Vec2 worldPos) const;
    [[nodiscard]] Vec2 screenToWorld(Vec2 screenPos) const;

    void renderScene(const Room& room,
                     const Player& player,
                     const AssetManager& assets,
                     Vec2 mouseScreenPos,
                     const SceneOverlayState& overlay);

private:
    enum class RenderKind : std::uint8_t {
        Wall,
        InteractiveProp,
        Player,
        Enemy,
    };

    struct RenderItem {
        float sortY = 0.0f;
        RenderKind kind = RenderKind::Wall;
        int tileX = 0;
        int tileY = 0;
        const Enemy* enemy = nullptr;
        const InteractiveObject* prop = nullptr;
    };

    bool ensureLightmapSize(int width, int height);
    void drawTextureOrRect(const AssetManager& assets,
                           const std::string& textureKey,
                           const SDL_FRect& dstRect,
                           ColorRGBA fallbackColor);
    void drawItemGraphic(const AssetManager& assets,
                         const ItemInstance& item,
                         const SDL_FRect& dstRect);
    void drawScaledText(float x,
                        float y,
                        float scale,
                        ColorRGBA color,
                        const std::string& text);

    void renderFloorPass(const Room& room, const AssetManager& assets);
    void renderCorpsesItemsAndNotesPass(const Room& room, const AssetManager& assets);
    void renderWallBlock(const Room& room, const AssetManager& assets, int tx, int ty);
    void renderInteractiveProp(const InteractiveObject& prop, const AssetManager& assets);
    void renderEnemy(const Enemy& enemy, const AssetManager& assets);
    void renderPlayer(const Player& player, const AssetManager& assets);
    void renderCombatWorldVfx(const SceneOverlayState& overlay);
    void renderLightingPass(const Room& room,
                            const Player& player,
                            const AssetManager& assets,
                            const SceneOverlayState& overlay,
                            int outputWidth,
                            int outputHeight);
    void renderNoiseRingsPass(const SceneOverlayState& overlay);
    void renderSixthSensePass(const Player& player, const SceneOverlayState& overlay);
    void renderHudPass(const Player& player,
                       const AssetManager& assets,
                       const SceneOverlayState& overlay);
    void renderProceduralRadialGlow(Vec2 center,
                                    float radius,
                                    SDL_FColor innerColor);
    void renderProceduralFlashlightCone(Vec2 origin,
                                        float angleRadians,
                                        float range);
    void renderReticle(Vec2 mouseScreenPos);

    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* lightmapTexture_ = nullptr;
    int lightmapWidth_ = 0;
    int lightmapHeight_ = 0;

    Vec2 cameraWorld_{0.0f, 0.0f};
    int viewportWidth_ = 1280;
    int viewportHeight_ = 720;

    std::vector<RenderItem> renderQueue_;
};

} // namespace hackathon
