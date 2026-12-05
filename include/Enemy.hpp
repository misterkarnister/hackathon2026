#pragma once

#include "Types.hpp"

#include <cstdint>

namespace hackathon {

class Player;
class Room;

enum class EnemyState : std::uint8_t {
    Idle = 0,
    Investigating,
    Chasing,
    Dead,
};

class Enemy {
public:
    static constexpr float kColliderWidth = 28.0f;
    static constexpr float kColliderHeight = 18.0f;
    static constexpr float kVisualWidth = 34.0f;
    static constexpr float kVisualHeight = 50.0f;

    explicit Enemy(Vec2 spawnWorldPos);
    virtual ~Enemy() = default;

    Enemy(const Enemy&) = delete;
    Enemy& operator=(const Enemy&) = delete;

    virtual void update(float deltaSeconds, Player& player, const Room& room) = 0;
    virtual void alertToNoise(Vec2 noiseOrigin, float noiseRadius);
    virtual void takeDamage(float amount, Vec2 knockbackVelocity, const Room& room);

    [[nodiscard]] virtual const char* textureKey() const = 0;

    [[nodiscard]] bool isAlive() const { return state_ != EnemyState::Dead && health_ > 0.0f; }
    [[nodiscard]] EnemyState state() const { return state_; }
    [[nodiscard]] Vec2 position() const { return position_; }
    [[nodiscard]] float health() const { return health_; }
    [[nodiscard]] float maxHealth() const { return maxHealth_; }
    [[nodiscard]] float hitFlashRatio() const;
    [[nodiscard]] AABB collider() const;
    [[nodiscard]] AABB hitBox() const;

protected:
    [[nodiscard]] static AABB colliderAt(Vec2 feetPos);
    void moveWithCollisions(Vec2 delta, const Room& room);
    void updateTimersAndKnockback(float deltaSeconds, const Room& room);

    Vec2 position_{0.0f, 0.0f};
    Vec2 homePosition_{0.0f, 0.0f};
    Vec2 targetPosition_{0.0f, 0.0f};
    Vec2 knockbackVelocity_{0.0f, 0.0f};

    float health_ = 70.0f;
    float maxHealth_ = 70.0f;
    float chaseSpeed_ = 128.0f;
    float investigateSpeed_ = 88.0f;
    float sightRange_ = 285.0f;
    float attackRange_ = 38.0f;
    float attackDamage_ = 18.0f;
    float attackCooldown_ = 0.95f;

    float attackTimer_ = 0.0f;
    float hitFlashTimer_ = 0.0f;
    float alertMemoryTimer_ = 0.0f;
    EnemyState state_ = EnemyState::Idle;
};

class CommonEnemy final : public Enemy {
public:
    explicit CommonEnemy(Vec2 spawnWorldPos);

    void update(float deltaSeconds, Player& player, const Room& room) override;
    [[nodiscard]] const char* textureKey() const override { return "enemy_common"; }

private:
    float idlePhase_ = 0.0f;
};

} // namespace hackathon
