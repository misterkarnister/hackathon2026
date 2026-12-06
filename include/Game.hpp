#pragma once

#include "AssetManager.hpp"
#include "AudioManager.hpp"
#include "GameplayEvent.hpp"
#include "HexSystem.hpp"
#include "Notebook.hpp"
#include "Player.hpp"
#include "Renderer25D.hpp"
#include "Room.hpp"
#include "SdlContext.hpp"
#include "Timer.hpp"
#include "Types.hpp"
#include "UiSystem.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_video.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace hackathon {

class Game {
public:
    Game() = default;
    ~Game();

    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    bool init(const char* title, int width, int height);
    void run();
    void shutdown();

private:
    bool loadWorldMap();
    void restartRun();

    void pollEvents();
    void handleEvent(const SDL_Event& event);
    void updateMousePosition();
    void update(double deltaSeconds);
    void updateVfx(float dt);
    void updateEcholocation(float dt);
    void updateSixthSense(float dt);
    void updateHexTransformation(float dt);
    bool activateTransformationPact();
    void finishHexTransformation();
    void updateGlassTraps(float dt);
    void updateWorldPrompt();
    void updateMusic(float dt);
    void updateMenuCamera(float dt);
    void render();

    void queueGameplayEvent(GameplayEvent event);
    void dispatchGameplayEvents();
    void handleGlassStep(const GameplayEvent& event);
    void handleKeyPickedUp(const GameplayEvent& event);
    void handlePosterRead(const GameplayEvent& event);

    // Audio hooks intentionally empty until SFX assets are wired.
    void onGlassStep(Vec2 position);
    void onDepartmentKeyPickedUp(const std::string& keyId);
    void onPosterRead(const std::string& posterId);

    void handleInteractKey();
    void performPrimaryAttack();
    void performMeleeAttack(const ItemInstance& weapon);
    void performPistolAttack(const ItemInstance& weapon);

    SdlContext sdl_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    AssetManager assets_;
    AudioManager audio_;
    Renderer25D renderer25d_;
    Timer timer_;

    Room worldMap_;
    Player player_;
    HexSystem hexSystem_;
    Notebook notebook_;
    UiSystem ui_;

    std::size_t lastSelectedSlot_ = 0;

    std::vector<MeleeSlashVfx> meleeSlashes_;
    std::vector<BulletTracerVfx> bulletTracers_;
    std::vector<NoiseRingVfx> noiseRings_;
    std::vector<SixthSensePulseVfx> sixthSensePulses_;
    std::vector<EcholocationPulseVfx> echolocationPulses_;
    HexTransformationVfx transformationVfx_{};
    float transformationFrameTimer_ = 0.0f;
    std::string transformationHexId_;
    InteractiveObject* transformationAltar_ = nullptr;
    Vec2 transformationAltarPosition_{};
    bool transformationPactActivated_ = false;

    std::optional<WorldPrompt> activeWorldPrompt_;
    std::string transientPromptText_;
    Vec2 transientPromptPos_{};
    float transientPromptTimer_ = 0.0f;

    std::vector<GameplayEvent> eventQueue_;
    std::unordered_map<int, float> glassCooldowns_;
    int lastPlayerTileKey_ = -1;
    bool departmentKeyEventFired_ = false;

    float sixthSenseTimer_ = 0.75f;
    float echolocationTimer_ = 0.0f;
    bool echolocationActiveLast_ = false;
    float sixthSenseSoundCooldown_ = 0.0f;
    float stepSoundTimer_ = 0.0f;
    float monsterMusicTimer_ = 0.0f;
    bool playerAliveLastFrame_ = true;
    std::uint32_t rngState_ = 0x9E3779B9u;

    Vec2 mouseRenderPos_{640.0f, 360.0f};
    float menuCameraTime_ = 0.0f;
    bool running_ = false;
};

} // namespace hackathon
