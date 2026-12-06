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
class Notebook;
class Player;
class Texture;

struct MeleeSlashVfx {
    Vec2 originWorld{};
    float angleRadians = 0.0f;
    float range = 76.0f;
    float timer = 0.0f;
    float duration = 0.16f;
    // Tint driven by the active hex pact so each curse reads differently.
    SDL_FColor color{0.92f, 0.95f, 1.0f, 1.0f};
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
    Vec2 originWorld{};
    float maxRadius = 58.0f;
    float timer = 0.0f;
    float duration = 1.30f;
};

struct EcholocationPulseVfx {
    Vec2 originWorld{};
    float maxRadius = 768.0f;
    float timer = 0.0f;
    float duration = 2.0f;
};

struct HexTransformationVfx {
    bool active = false;
    int frame = 1;
    Vec2 altarPositionWorld{};
    Vec2 playerPositionWorld{};
    float elapsedSeconds = 0.0f;
    // Time spent inside the current frame. Used to fade the entrance and the
    // culmination overlay independently of the frame index.
    float frameElapsedSeconds = 0.0f;
    // After the final frame holds, the ritual dissolves back into the idle pose
    // while the energy overlay lingers and fades out.
    bool afterglow = false;
    float afterglowProgress = 0.0f;
};

struct WorldPrompt {
    Vec2 worldPos{};
    std::string text;
};

struct SceneOverlayState {
    const std::vector<MeleeSlashVfx>* meleeSlashes = nullptr;
    const std::vector<BulletTracerVfx>* bulletTracers = nullptr;
    const std::vector<NoiseRingVfx>* noiseRings = nullptr;
    const std::vector<SixthSensePulseVfx>* sixthSensePulses = nullptr;
    const std::vector<EcholocationPulseVfx>* echolocationPulses = nullptr;
    const WorldPrompt* worldPrompt = nullptr;
    bool hideReticle = false;
    const HexTransformationVfx* transformation = nullptr;
    // Used by the title screen: keeps the same near-black lighting as gameplay,
    // reveals only a small aura at the flythrough focus, and hides dynamic
    // objects (hex altars, glass, props, enemies, items), the player and reticle.
    bool menuBackground = false;
};

class Renderer25D {
public:
    Renderer25D() = default;
    ~Renderer25D();

    Renderer25D(const Renderer25D&) = delete;
    Renderer25D& operator=(const Renderer25D&) = delete;

    bool init(SDL_Renderer* renderer);
    void shutdown();

    void updateCamera(Vec2 playerWorldPos);
    void clearFogOfWar();

    [[nodiscard]] Vec2 worldToScreen(Vec2 worldPos) const;
    [[nodiscard]] Vec2 screenToWorld(Vec2 screenPos) const;

    [[nodiscard]] static bool isPointInFlashlightCone(const Room& room,
                                                      const Player& player,
                                                      Vec2 targetWorldPos);

    void renderScene(const Room& room,
                     const Player& player,
                     const AssetManager& assets,
                     const Notebook& notebook,
                     Vec2 mouseScreenPos,
                     const SceneOverlayState& overlay);

private:
    enum class RenderKind : std::uint8_t {
        Wall,
        ClosedDoor,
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
        const WorldDoor* door = nullptr;
    };

    bool ensureLightmapSize(int width, int height);
    void drawTextureOrRect(const AssetManager& assets,
                           const std::string& textureKey,
                           const SDL_FRect& dstRect,
                           ColorRGBA fallbackColor);
    void drawTextureTintedOrRect(const AssetManager& assets,
                                 const std::string& textureKey,
                                 const SDL_FRect& dstRect,
                                 ColorRGBA tint,
                                 ColorRGBA fallbackColor);
    void drawItemGraphic(const AssetManager& assets,
                         const ItemInstance& item,
                         const SDL_FRect& dstRect);
    void drawScaledText(float x,
                        float y,
                        float scale,
                        ColorRGBA color,
                        const std::string& text);

    void renderFloorPass(const Room& room,
                         const AssetManager& assets,
                         const Player& player,
                         const SceneOverlayState& overlay,
                         int minTx,
                         int maxTx,
                         int minTy,
                         int maxTy);
    void renderFloorDecals(const Room& room,
                           const AssetManager& assets,
                           const Player& player,
                           const SceneOverlayState& overlay,
                           int minTx,
                           int maxTx,
                           int minTy,
                           int maxTy);
    void renderCorpsesItemsAndNotesPass(const Room& room,
                                        const AssetManager& assets,
                                        const Player& player,
                                        const SceneOverlayState& overlay);
    void renderWallBlock(const Room& room,
                         const AssetManager& assets,
                         const Notebook& notebook,
                         int tx,
                         int ty);
    void renderWallFrontDetails(const Room& room,
                                const AssetManager& assets,
                                const Notebook& notebook,
                                int tx,
                                int ty,
                                const SDL_FRect& frontRect);
    void renderClosedDoorBlock(const WorldDoor& door, const AssetManager& assets);
    void renderInteractiveProp(const InteractiveObject& prop, const AssetManager& assets);
    void renderEnemy(const Enemy& enemy, const AssetManager& assets);
    void renderPlayer(const Player& player,
                      const AssetManager& assets,
                      const HexTransformationVfx* transformation);
    void renderCombatWorldVfx(const SceneOverlayState& overlay);
    void renderMeleePactOverlays(const Player& player,
                                 const AssetManager& assets,
                                 const SDL_FRect& attackRect,
                                 const SDL_FRect& source,
                                 float spriteScale,
                                 int faceRow,
                                 int frameColumn);
    void renderLightingPass(const Room& room,
                            const Player& player,
                            const AssetManager& assets,
                            const SceneOverlayState& overlay,
                            int outputWidth,
                            int outputHeight);
    void renderNoiseRingsPass(const SceneOverlayState& overlay);
    void renderSixthSensePass(const SceneOverlayState& overlay);
    void renderEcholocationPass(const Room& room,
                                const Player& player,
                                const SceneOverlayState& overlay);
    void renderPostEffectsPass(const Player& player, const SceneOverlayState& overlay);
    void renderProceduralRadialGlow(Vec2 center,
                                    float radius,
                                    SDL_FColor innerColor);
    void renderEllipseShadow(Vec2 center,
                             float radiusX,
                             float radiusY,
                             SDL_FColor innerColor);
    void renderWallClippedFlashlightCone(const Room& room,
                                         const Player& player,
                                         const Texture* optionalConeTex);
    void renderOccludedRadialLight(const Room& room,
                                   Vec2 originWorld,
                                   float radius,
                                   int rayCount,
                                   SDL_FColor innerColor,
                                   float edgeFactor);
    [[nodiscard]] static float occludedRayLength(const Room& room,
                                                 Vec2 originWorld,
                                                 Vec2 dir,
                                                 float maxRange);
    void renderReticle(Vec2 mouseScreenPos);
    void updateFogOfWar(const Room& room,
                        const Player& player,
                        const SceneOverlayState& overlay);
    [[nodiscard]] bool isWorldPositionVisible(const Room& room,
                                              const Player& player,
                                              const SceneOverlayState& overlay,
                                              Vec2 worldPos) const;
    [[nodiscard]] bool isFogTileDiscovered(int tx, int ty) const;

    SDL_Renderer* renderer_ = nullptr;
    SDL_Texture* lightmapTexture_ = nullptr;
    int lightmapWidth_ = 0;
    int lightmapHeight_ = 0;

    Vec2 cameraWorld_{0.0f, 0.0f};
    int viewportWidth_ = 1280;
    int viewportHeight_ = 720;

    std::vector<std::uint8_t> discoveredFogTiles_;
    int fogWidth_ = 0;
    std::vector<RenderItem> renderQueue_;
};

} // namespace hackathon
