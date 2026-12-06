#include "Player.hpp"

#include "HexSystem.hpp"
#include "Room.hpp"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hackathon {

namespace {
constexpr float kHurtFlashDuration = 0.30f;
constexpr float kKnockbackDecay = 11.0f;
constexpr float kWalkFrameDuration = 0.11f;
} // namespace

void Player::reset() {
    moveDirection_ = {0.0f, 0.0f};
    knockbackVelocity_ = {0.0f, 0.0f};
    aimAngleRadians_ = 0.0f;
    attackCooldownTimer_ = 0.0f;
    hurtFlashTimer_ = 0.0f;
    pistolReloadTimer_ = 0.0f;
    pistolReloadDuration_ = 0.0f;
    meleeWearToggle_ = false;
    movementLocked_ = false;
    isWalking_ = false;
    facing_ = Facing::Down;
    walkFrame_ = 0;
    walkAnimTimer_ = 0.0f;
    attackAnimation_ = AttackAnimation::None;
    attackFacing_ = Facing::Down;
    attackAnimationTimer_ = 0.0f;
    attackAnimationDuration_ = 0.0f;
    senses_ = PlayerSenses{};
    hexBonuses_ = PlayerHexBonuses{};
    inventory_.clear();
}

void Player::setPosition(Vec2 feetWorldPos) {
    position_ = feetWorldPos;
    knockbackVelocity_ = {0.0f, 0.0f};
}

void Player::setMovementLocked(bool locked) {
    movementLocked_ = locked;
    if (locked) {
        moveDirection_ = {0.0f, 0.0f};
        knockbackVelocity_ = {0.0f, 0.0f};
        isWalking_ = false;
        walkFrame_ = 0;
        walkAnimTimer_ = 0.0f;
    }
}

void Player::handleInput(const bool* keyboardState) {
    if (keyboardState == nullptr || !isAlive() || movementLocked_) {
        moveDirection_ = {0.0f, 0.0f};
        return;
    }

    Vec2 dir{0.0f, 0.0f};
    if (keyboardState[SDL_SCANCODE_W]) {
        dir.y -= 1.0f;
    }
    if (keyboardState[SDL_SCANCODE_S]) {
        dir.y += 1.0f;
    }
    if (keyboardState[SDL_SCANCODE_A]) {
        dir.x -= 1.0f;
    }
    if (keyboardState[SDL_SCANCODE_D]) {
        dir.x += 1.0f;
    }

    moveDirection_ = dir.normalized();
}

void Player::updateAim(Vec2 mouseWorldPos) {
    if (!isAlive()) {
        return;
    }
    const Vec2 shoulderPos{position_.x, position_.y - kFlashlightHeightOffset};
    const Vec2 delta = mouseWorldPos - shoulderPos;
    if (delta.lengthSquared() > 0.001f) {
        aimAngleRadians_ = std::atan2(delta.y, delta.x);
    }
}

void Player::update(float deltaSeconds, const Room& room) {
    if (attackCooldownTimer_ > 0.0f) {
        attackCooldownTimer_ = std::max(0.0f, attackCooldownTimer_ - deltaSeconds);
    }
    if (hurtFlashTimer_ > 0.0f) {
        hurtFlashTimer_ = std::max(0.0f, hurtFlashTimer_ - deltaSeconds);
    }
    if (pistolReloadTimer_ > 0.0f) {
        pistolReloadTimer_ = std::max(0.0f, pistolReloadTimer_ - deltaSeconds);
        if (pistolReloadTimer_ <= 0.0f) {
            std::string feedback;
            inventory_.reloadPistol(feedback);
        }
    }
    if (attackAnimation_ != AttackAnimation::None) {
        attackAnimationTimer_ = std::max(0.0f, attackAnimationTimer_ - deltaSeconds);
        if (attackAnimationTimer_ <= 0.0f) {
            attackAnimation_ = AttackAnimation::None;
        }
    }

    if (movementLocked_) {
        moveDirection_ = {0.0f, 0.0f};
        knockbackVelocity_ = {0.0f, 0.0f};
        isWalking_ = false;
        walkFrame_ = 0;
        walkAnimTimer_ = 0.0f;
        return;
    }

    if (knockbackVelocity_.lengthSquared() > 1.0f) {
        applyStepWithSliding(knockbackVelocity_ * deltaSeconds, room);
        knockbackVelocity_ =
            knockbackVelocity_ * std::exp(-kKnockbackDecay * deltaSeconds);
    } else {
        knockbackVelocity_ = {0.0f, 0.0f};
    }

    if (!isAlive()) {
        isWalking_ = false;
        walkFrame_ = 0;
        walkAnimTimer_ = 0.0f;
        return;
    }

    updateWalkAnimation(deltaSeconds);

    const Vec2 velocity = moveDirection_ * senses_.moveSpeed;
    applyStepWithSliding(velocity * deltaSeconds, room);
}

void Player::updateWalkAnimation(float deltaSeconds) {
    const bool moving = moveDirection_.lengthSquared() > 0.0001f;
    isWalking_ = moving;

    if (!moving) {
        walkFrame_ = 0;
        walkAnimTimer_ = 0.0f;
        return;
    }

    facing_ = facingFromDirection(moveDirection_);
    walkAnimTimer_ += deltaSeconds;
    while (walkAnimTimer_ >= kWalkFrameDuration) {
        walkAnimTimer_ -= kWalkFrameDuration;
        walkFrame_ = (walkFrame_ + 1) % kWalkFrameCount;
    }
}

Player::Facing Player::facingFromDirection(Vec2 direction) {
    if (std::abs(direction.x) > std::abs(direction.y)) {
        return direction.x < 0.0f ? Facing::Left : Facing::Right;
    }
    return direction.y < 0.0f ? Facing::Up : Facing::Down;
}

void Player::recalculateHexEffects(const HexSystem& hexSystem) {
    float vision = PlayerSenses::kBaseVisionRange;
    float visionFovMultiplier = 1.0f;
    float visionFovKeepHalf = 0.0f;
    float speed = PlayerSenses::kBaseMoveSpeed;
    float maxHp = PlayerSenses::kBaseMaxHealth;
    float sixthRange = PlayerSenses::kBaseSixthSenseRange;
    bool hallucinations = false;
    bool disableSixth = false;
    bool flashlightDisabled = false;

    PlayerHexBonuses bonuses{};
    int inventorySlotsDelta = 0;

    for (const auto& hexId : hexSystem.activeHexIds()) {
        const HexDeal* deal = hexSystem.findDeal(hexId);
        if (deal == nullptr) {
            continue;
        }
        vision *= deal->visionMultiplier;
        visionFovMultiplier *= deal->visionFovMultiplier;
        if (deal->visionFovKeepHalf != 0) {
            visionFovKeepHalf = static_cast<float>(deal->visionFovKeepHalf);
        }
        speed *= deal->moveSpeedMultiplier;
        maxHp += deal->maxHealthDelta;
        sixthRange *= deal->sixthSenseMultiplier;
        hallucinations = hallucinations || deal->causesHallucinations;
        disableSixth = disableSixth || deal->disablesSixthSense;
        flashlightDisabled = flashlightDisabled || deal->disablesFlashlight;

        bonuses.meleeDamageMultiplier *= deal->meleeDamageMultiplier;
        bonuses.meleeReinforced = bonuses.meleeReinforced || deal->meleeReinforced;
        bonuses.pistolDamageMultiplier *= deal->pistolDamageMultiplier;
        bonuses.pistolNoiseMultiplier *= deal->pistolNoiseMultiplier;
        bonuses.pistolReloadMultiplier *= deal->pistolReloadMultiplier;
        bonuses.healOnKill += deal->healOnKill;
        bonuses.silentSteps = bonuses.silentSteps || deal->silentSteps;
        bonuses.glassImmune = bonuses.glassImmune || deal->glassImmune;
        bonuses.echolocationActive =
            bonuses.echolocationActive || deal->echolocationActive;
        bonuses.sixthSenseThroughWalls =
            bonuses.sixthSenseThroughWalls || deal->sixthSenseThroughWalls;
        bonuses.overlayEyeActive =
            bonuses.overlayEyeActive || hexId == "utracone_oko";
        bonuses.overlayHandActive =
            bonuses.overlayHandActive || hexId == "zmiazdzona_dlon";
        bonuses.overlayVeinsActive =
            bonuses.overlayVeinsActive || hexId == "wypalone_zyly";
        inventorySlotsDelta += deal->inventorySlotsDelta;
    }

    const float baseHalfAngle = PlayerSenses::kBaseVisionHalfAngleRad;
    const float fovHalfAngle = baseHalfAngle * visionFovMultiplier;
    const float fovCutOffset = std::max(0.0f, baseHalfAngle - fovHalfAngle);
    const float fovCenterOffset = visionFovKeepHalf > 0.0f
                                      ? fovCutOffset
                                      : (visionFovKeepHalf < 0.0f ? -fovCutOffset : 0.0f);

    senses_.visionRange = std::clamp(vision, 120.0f, 900.0f);
    senses_.visionHalfAngleRad = std::clamp(fovHalfAngle, 0.18f, 0.95f);
    senses_.visionConeCenterRad = fovCenterOffset;
    senses_.moveSpeed = std::clamp(speed, 85.0f, 420.0f);
    senses_.maxHealth = std::clamp(maxHp, 20.0f, 250.0f);
    senses_.health = std::min(senses_.health, senses_.maxHealth);
    senses_.sixthSenseRange = std::clamp(sixthRange, 100.0f, 950.0f);
    senses_.sixthSenseHallucinations = hallucinations;
    senses_.sixthSenseDisabled = disableSixth;
    senses_.flashlightDisabled = flashlightDisabled;

    const int capacity = std::clamp(
        static_cast<int>(Inventory::kMaxSlots) + inventorySlotsDelta,
        1,
        static_cast<int>(Inventory::kMaxSlots));
    inventory_.setCapacity(static_cast<std::size_t>(capacity));
    bonuses.inventorySlotsDelta =
        capacity - static_cast<int>(Inventory::kMaxSlots);

    hexBonuses_ = bonuses;
}

void Player::startAttackAnimation(AttackAnimation animation,
                                  Vec2 aimDirection,
                                  float durationSeconds) {
    if (animation == AttackAnimation::None) {
        return;
    }

    attackAnimation_ = animation;
    attackAnimationDuration_ = std::max(0.05f, durationSeconds);
    attackAnimationTimer_ = attackAnimationDuration_;
    if (aimDirection.lengthSquared() > 0.0001f) {
        attackFacing_ = facingFromDirection(aimDirection);
    } else {
        attackFacing_ = facing_;
    }
}

int Player::attackAnimationFrame() const {
    if (!isAttackAnimating()) {
        return 0;
    }
    const float duration = std::max(0.0001f, attackAnimationDuration_);
    const float progress = 1.0f - (attackAnimationTimer_ / duration);
    const int frame =
        static_cast<int>(progress * static_cast<float>(kAttackFrameCount));
    return std::clamp(frame, 0, kAttackFrameCount - 1);
}

void Player::startPistolReload(float durationSeconds) {
    pistolReloadDuration_ = std::max(0.05f, durationSeconds);
    pistolReloadTimer_ = pistolReloadDuration_;
}

float Player::reloadProgress() const {
    if (pistolReloadTimer_ <= 0.0f || pistolReloadDuration_ <= 0.0f) {
        return 1.0f;
    }
    return std::clamp(
        1.0f - (pistolReloadTimer_ / pistolReloadDuration_), 0.0f, 1.0f);
}

bool Player::shouldConsumeMeleeDurability() {
    if (!hexBonuses_.meleeReinforced) {
        return true;
    }
    meleeWearToggle_ = !meleeWearToggle_;
    return meleeWearToggle_;
}

float Player::heal(float amount) {
    if (amount <= 0.0f || !isAlive()) {
        return 0.0f;
    }
    const float before = senses_.health;
    senses_.health = std::min(senses_.maxHealth, senses_.health + amount);
    return senses_.health - before;
}

void Player::takeDamage(float amount, Vec2 knockbackVelocity, const Room& room) {
    if (amount <= 0.0f || !isAlive()) {
        return;
    }
    senses_.health = std::max(0.0f, senses_.health - amount);
    hurtFlashTimer_ = kHurtFlashDuration;
    if (!movementLocked_) {
        knockbackVelocity_ = knockbackVelocity;
        applyStepWithSliding(knockbackVelocity * 0.03f, room);
    }
}

float Player::hurtFlashRatio() const {
    return std::clamp(hurtFlashTimer_ / kHurtFlashDuration, 0.0f, 1.0f);
}

void Player::applyStepWithSliding(Vec2 step, const Room& room) {
    if (std::abs(step.x) > 0.0f) {
        const Vec2 candidateX{position_.x + step.x, position_.y};
        if (!room.collidesWithWalls(colliderAt(candidateX))) {
            position_.x = candidateX.x;
        } else {
            const float signX = step.x > 0.0f ? 1.0f : -1.0f;
            const int maxPixels = static_cast<int>(std::ceil(std::abs(step.x)));
            for (int i = 0; i < maxPixels; ++i) {
                const Vec2 micro{position_.x + signX * 0.5f, position_.y};
                if (room.collidesWithWalls(colliderAt(micro))) {
                    break;
                }
                position_.x = micro.x;
            }
        }
    }

    if (std::abs(step.y) > 0.0f) {
        const Vec2 candidateY{position_.x, position_.y + step.y};
        if (!room.collidesWithWalls(colliderAt(candidateY))) {
            position_.y = candidateY.y;
        } else {
            const float signY = step.y > 0.0f ? 1.0f : -1.0f;
            const int maxPixels = static_cast<int>(std::ceil(std::abs(step.y)));
            for (int i = 0; i < maxPixels; ++i) {
                const Vec2 micro{position_.x, position_.y + signY * 0.5f};
                if (room.collidesWithWalls(colliderAt(micro))) {
                    break;
                }
                position_.y = micro.y;
            }
        }
    }
}

Vec2 Player::flashlightOriginWorld() const {
    return Vec2{
        position_.x + std::cos(aimAngleRadians_) * 10.0f,
        position_.y - kFlashlightHeightOffset + std::sin(aimAngleRadians_) * 8.0f,
    };
}

Vec2 Player::aimDirection() const {
    return Vec2{std::cos(aimAngleRadians_), std::sin(aimAngleRadians_)};
}

float Player::aimAngleDegrees() const {
    return aimAngleRadians_ * (180.0f / std::numbers::pi_v<float>);
}

AABB Player::collider() const {
    return colliderAt(position_);
}

AABB Player::colliderAt(Vec2 feetPos) {
    return AABB{
        feetPos.x - kColliderWidth * 0.5f,
        feetPos.y - kColliderHeight * 0.5f,
        kColliderWidth,
        kColliderHeight,
    };
}

} // namespace hackathon
