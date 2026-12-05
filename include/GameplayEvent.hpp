#pragma once

#include "Types.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace hackathon {

enum class GameplayEventType : std::uint8_t {
    GlassStepped = 0,
    KeyPickedUp,
    PosterRead,
};

// Lightweight gameplay signal consumed once per frame by Game::dispatchGameplayEvents.
// Keeps detection (Player/Room) separate from consequences (AI, HUD, SFX hooks).
struct GameplayEvent {
    GameplayEventType type = GameplayEventType::GlassStepped;
    Vec2 position{};
    std::string subjectId;
    float radius = 0.0f;

    static GameplayEvent glass(Vec2 position, float radius) {
        GameplayEvent event;
        event.type = GameplayEventType::GlassStepped;
        event.position = position;
        event.radius = radius;
        return event;
    }

    static GameplayEvent key(Vec2 position, std::string keyId) {
        GameplayEvent event;
        event.type = GameplayEventType::KeyPickedUp;
        event.position = position;
        event.subjectId = std::move(keyId);
        return event;
    }

    static GameplayEvent poster(Vec2 position, std::string posterId) {
        GameplayEvent event;
        event.type = GameplayEventType::PosterRead;
        event.position = position;
        event.subjectId = std::move(posterId);
        return event;
    }
};

} // namespace hackathon
