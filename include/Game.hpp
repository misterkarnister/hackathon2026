#pragma once

#include "AssetManager.hpp"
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
    bool loadRooms();
    void restartRun();
    bool switchToRoom(const std::string& roomId, int spawnTileX, int spawnTileY);
    [[nodiscard]] const Room* currentRoom() const;
    [[nodiscard]] Room* currentRoomMutable();

    void pollEvents();
    void handleEvent(const SDL_Event& event);
    void updateMousePosition();
    void update(double deltaSeconds);
    void updateVfx(float dt);
    void updateSixthSense(float dt, const Room& room);
    void render();

    void handleInteractKey();
    void tryPickupNearestItem();
    void tryDropSelectedItem();
    void performPrimaryAttack();
    void performMeleeAttack(const ItemInstance& weapon, Room& room);
    void performPistolAttack(const ItemInstance& weapon, Room& room);
    void showStatus(const std::string& message, float durationSeconds = 2.6f);

    SdlContext sdl_;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    AssetManager assets_;
    Renderer25D renderer25d_;
    Timer timer_;

    Player player_;
    HexSystem hexSystem_;
    Notebook notebook_;
    UiSystem ui_;

    std::unordered_map<std::string, Room> rooms_;
    std::string currentRoomId_;
    std::size_t lastSelectedSlot_ = 0;

    std::vector<MeleeSlashVfx> meleeSlashes_;
    std::vector<BulletTracerVfx> bulletTracers_;
    std::vector<NoiseRingVfx> noiseRings_;
    std::vector<SixthSensePulseVfx> sixthSensePulses_;

    float sixthSenseTimer_ = 0.6f;
    std::uint32_t rngState_ = 0x9E3779B9u;

    std::string interactionPrompt_;
    std::string statusMessage_;
    float statusTimer_ = 0.0f;
    float statusDuration_ = 2.6f;

    Vec2 mouseRenderPos_{640.0f, 360.0f};
    float doorCooldownSeconds_ = 0.0f;
    float transitionFadeAlpha_ = 0.0f;
    bool running_ = false;
};

} // namespace hackathon
