#pragma once

#include "Inventory.hpp"
#include "Types.hpp"

namespace hackathon {

class HexSystem;
class Room;

class Player {
public:
    enum class Facing {
        Down,
        Up,
        Left,
        Right,
    };

    enum class AttackAnimation {
        None,
        Melee,
        Pistol,
    };

    static constexpr int kWalkFrameCount = 4;
    static constexpr int kAttackFrameCount = 4;
    static constexpr float kColliderWidth = 28.0f;
    static constexpr float kColliderHeight = 18.0f;
    static constexpr float kVisualWidth = 30.0f;
    static constexpr float kVisualHeight = 48.0f;
    static constexpr float kFlashlightHeightOffset = 24.0f;

    Player() = default;

    void reset();
    void setPosition(Vec2 feetWorldPos);
    void setMovementLocked(bool locked);
    void handleInput(const bool* keyboardState);
    void updateAim(Vec2 mouseWorldPos);
    void update(float deltaSeconds, const Room& room);

    void recalculateHexEffects(const HexSystem& hexSystem);
    [[nodiscard]] bool shouldConsumeMeleeDurability();

    void startPistolReload(float durationSeconds);
    [[nodiscard]] bool isReloading() const { return pistolReloadTimer_ > 0.0f; }
    [[nodiscard]] float reloadProgress() const;

    float heal(float amount);
    void takeDamage(float amount, Vec2 knockbackVelocity, const Room& room);

    [[nodiscard]] bool isAlive() const { return senses_.health > 0.0f; }
    [[nodiscard]] bool canAttack() const { return isAlive() && attackCooldownTimer_ <= 0.0f; }
    void startAttackCooldown(float cooldownSeconds) { attackCooldownTimer_ = cooldownSeconds; }
    [[nodiscard]] float hurtFlashRatio() const;

    // Starts the one-shot attack animation. It overrides walk/idle visuals until
    // the timer runs out, and faces the direction the attack was aimed at.
    void startAttackAnimation(AttackAnimation animation,
                              Vec2 aimDirection,
                              float durationSeconds);
    [[nodiscard]] bool isAttackAnimating() const {
        return attackAnimation_ != AttackAnimation::None && attackAnimationTimer_ > 0.0f;
    }
    [[nodiscard]] AttackAnimation attackAnimation() const { return attackAnimation_; }
    [[nodiscard]] int attackAnimationFrame() const;
    [[nodiscard]] Facing attackFacing() const { return attackFacing_; }

    [[nodiscard]] Vec2 position() const { return position_; }
    [[nodiscard]] bool isWalking() const { return isWalking_; }
    [[nodiscard]] Facing facing() const { return facing_; }
    [[nodiscard]] int walkFrame() const { return walkFrame_; }
    [[nodiscard]] Vec2 flashlightOriginWorld() const;
    [[nodiscard]] Vec2 aimDirection() const;
    [[nodiscard]] float aimAngleRadians() const { return aimAngleRadians_; }
    [[nodiscard]] float aimAngleDegrees() const;
    [[nodiscard]] AABB collider() const;

    [[nodiscard]] const PlayerSenses& senses() const { return senses_; }
    [[nodiscard]] PlayerSenses& senses() { return senses_; }
    [[nodiscard]] const PlayerHexBonuses& hexBonuses() const { return hexBonuses_; }

    [[nodiscard]] const Inventory& inventory() const { return inventory_; }
    [[nodiscard]] Inventory& inventory() { return inventory_; }

private:
    [[nodiscard]] static AABB colliderAt(Vec2 feetPos);
    [[nodiscard]] static Facing facingFromDirection(Vec2 direction);
    void updateWalkAnimation(float deltaSeconds);
    void applyStepWithSliding(Vec2 step, const Room& room);

    Vec2 position_{160.0f, 160.0f};
    Vec2 moveDirection_{0.0f, 0.0f};
    Vec2 knockbackVelocity_{0.0f, 0.0f};
    float aimAngleRadians_ = 0.0f;
    float attackCooldownTimer_ = 0.0f;
    float hurtFlashTimer_ = 0.0f;
    float pistolReloadTimer_ = 0.0f;
    float pistolReloadDuration_ = 0.0f;
    bool meleeWearToggle_ = false;
    bool movementLocked_ = false;
    bool isWalking_ = false;
    Facing facing_ = Facing::Down;
    int walkFrame_ = 0;
    float walkAnimTimer_ = 0.0f;

    AttackAnimation attackAnimation_ = AttackAnimation::None;
    Facing attackFacing_ = Facing::Down;
    float attackAnimationTimer_ = 0.0f;
    float attackAnimationDuration_ = 0.0f;

    PlayerSenses senses_{};
    PlayerHexBonuses hexBonuses_{};
    Inventory inventory_{};
};

} // namespace hackathon
