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

enum class EnemyAnimation : std::uint8_t {
    Idle = 0,
    Walk,
    Attack,
    Death,
};

enum class EnemyFacing : std::uint8_t {
    Down = 0,
    Up,
    Left,
    Right,
};

class Enemy {
public:
    static constexpr int kAnimationFrameCount = 4;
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
    virtual void onAlarmTriggered(Vec2 lureWorldPos);
    virtual void takeDamage(float amount, Vec2 knockbackVelocity, const Room& room);
    void updateDeathAnimation(float deltaSeconds);

    [[nodiscard]] virtual const char* textureKey() const = 0;
    [[nodiscard]] virtual bool isBoss() const { return false; }
    [[nodiscard]] virtual float visualWidth() const { return kVisualWidth; }
    [[nodiscard]] virtual float visualHeight() const { return kVisualHeight; }

    [[nodiscard]] bool isAlive() const { return state_ != EnemyState::Dead && health_ > 0.0f; }
    [[nodiscard]] bool isDying() const { return !isAlive() && deathAnimTimer_ > 0.0f; }
    [[nodiscard]] EnemyState state() const { return state_; }
    [[nodiscard]] EnemyAnimation animation() const;
    [[nodiscard]] bool isAttacking() const { return isAlive() && attackAnimTimer_ > 0.0f; }
    [[nodiscard]] EnemyFacing facing() const { return facing_; }
    [[nodiscard]] int animationFrame() const { return animationFrame_; }
    [[nodiscard]] int attackVariant() const { return attackVariant_; }
    [[nodiscard]] Vec2 position() const { return position_; }
    [[nodiscard]] Vec2 homePosition() const { return homePosition_; }
    [[nodiscard]] float health() const { return health_; }
    [[nodiscard]] float maxHealth() const { return maxHealth_; }
    [[nodiscard]] float hitFlashRatio() const;
    [[nodiscard]] AABB collider() const;
    [[nodiscard]] AABB hitBox() const;

protected:
    [[nodiscard]] static AABB colliderAt(Vec2 feetPos);
    [[nodiscard]] static EnemyFacing facingFromDirection(Vec2 direction);
    void moveWithCollisions(Vec2 delta, const Room& room);
    void updateTimersAndKnockback(float deltaSeconds, const Room& room);
    void beginAttackAnimation();
    void updateAnimation(float deltaSeconds);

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
    bool distractedByAlarm_ = false;
    Vec2 distractionTarget_{0.0f, 0.0f};
    float distractionTimer_ = 0.0f;
    EnemyState state_ = EnemyState::Idle;

    bool moving_ = false;
    bool movedThisFrame_ = false;
    EnemyFacing facing_ = EnemyFacing::Down;
    int walkFrame_ = 0;
    float walkAnimTimer_ = 0.0f;
    float attackAnimTimer_ = 0.0f;
    int attackVariant_ = -1;
    int animationFrame_ = 0;
    float deathAnimTimer_ = 0.0f;
};

class CommonEnemy final : public Enemy {
public:
    explicit CommonEnemy(Vec2 spawnWorldPos);

    void update(float deltaSeconds, Player& player, const Room& room) override;
    [[nodiscard]] const char* textureKey() const override { return "enemy_common"; }

private:
    float idlePhase_ = 0.0f;
};

class BossEnemy final : public Enemy {
public:
    static constexpr float kBossVisualWidth = 84.0f;
    static constexpr float kBossVisualHeight = 96.0f;

    explicit BossEnemy(Vec2 spawnWorldPos);

    void update(float deltaSeconds, Player& player, const Room& room) override;
    void onAlarmTriggered(Vec2 lureWorldPos) override;
    [[nodiscard]] const char* textureKey() const override { return "enemy_boss"; }
    [[nodiscard]] bool isBoss() const override { return true; }
    [[nodiscard]] float visualWidth() const override { return kBossVisualWidth; }
    [[nodiscard]] float visualHeight() const override { return kBossVisualHeight; }

private:
    bool enraged_ = false;
    float idlePhase_ = 0.0f;
};

} // namespace hackathon
