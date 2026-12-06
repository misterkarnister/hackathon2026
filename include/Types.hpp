#pragma once

#include <SDL3/SDL_rect.h>

#include <cmath>
#include <cstdint>

namespace hackathon {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2 operator+(const Vec2& rhs) const { return {x + rhs.x, y + rhs.y}; }
    constexpr Vec2 operator-(const Vec2& rhs) const { return {x - rhs.x, y - rhs.y}; }
    constexpr Vec2 operator*(float scalar) const { return {x * scalar, y * scalar}; }

    Vec2& operator+=(const Vec2& rhs) {
        x += rhs.x;
        y += rhs.y;
        return *this;
    }

    [[nodiscard]] float lengthSquared() const { return x * x + y * y; }
    [[nodiscard]] float length() const { return std::sqrt(lengthSquared()); }

    [[nodiscard]] Vec2 normalized() const {
        const float len = length();
        if (len <= 0.0001f) {
            return {0.0f, 0.0f};
        }
        return {x / len, y / len};
    }
};

struct ColorRGBA {
    std::uint8_t r = 255;
    std::uint8_t g = 255;
    std::uint8_t b = 255;
    std::uint8_t a = 255;
};

struct AABB {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] constexpr bool intersects(const AABB& other) const {
        return x < (other.x + other.w) && (x + w) > other.x &&
               y < (other.y + other.h) && (y + h) > other.y;
    }

    [[nodiscard]] constexpr bool containsPoint(Vec2 p) const {
        return p.x >= x && p.x <= (x + w) && p.y >= y && p.y <= (y + h);
    }

    [[nodiscard]] constexpr SDL_FRect toSdlRect() const { return SDL_FRect{x, y, w, h}; }
};

struct PlayerSenses {
    static constexpr float kBaseVisionRange = 420.0f;
    static constexpr float kBaseVisionHalfAngleRad = 0.68f; //68 max 95
    static constexpr float kBaseMoveSpeed = 210.0f;
    static constexpr float kBaseMaxHealth = 100.0f;
    static constexpr float kBaseSixthSenseRange = 380.0f;

    float visionRange = kBaseVisionRange;
    float visionHalfAngleRad = kBaseVisionHalfAngleRad;
    float visionConeCenterRad = 0.0f;
    float moveSpeed = kBaseMoveSpeed;
    float health = kBaseMaxHealth;
    float maxHealth = kBaseMaxHealth;
    float sixthSenseRange = kBaseSixthSenseRange;
    bool sixthSenseHallucinations = false;
    bool sixthSenseDisabled = false;
    bool flashlightDisabled = false;
};

struct PlayerHexBonuses {
    float meleeDamageMultiplier = 1.0f;
    bool meleeReinforced = false;
    float pistolDamageMultiplier = 1.0f;
    float pistolNoiseMultiplier = 1.0f;
    float pistolReloadMultiplier = 1.0f;
    float healOnKill = 0.0f;
    int inventorySlotsDelta = 0;
    bool silentSteps = false;
    bool glassImmune = false;
    bool sixthSenseThroughWalls = false;
    bool echolocationActive = false;
    bool overlayEyeActive = false;
    bool overlayHandActive = false;
    bool overlayVeinsActive = false;
};

} // namespace hackathon
