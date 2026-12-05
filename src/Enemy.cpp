#include "Enemy.hpp"

#include "Player.hpp"
#include "Room.hpp"

#include <algorithm>
#include <cmath>

namespace hackathon {

namespace {
constexpr float kHitFlashDuration = 0.14f;
constexpr float kKnockbackDamping = 10.0f;
constexpr float kWalkFrameDuration = 0.13f;
constexpr float kAttackAnimationDuration = 0.46f;
constexpr float kDeathAnimationDuration = 0.72f;
} // namespace

Enemy::Enemy(Vec2 spawnWorldPos)
    : position_(spawnWorldPos),
      homePosition_(spawnWorldPos),
      targetPosition_(spawnWorldPos) {}

void Enemy::alertToNoise(Vec2 noiseOrigin, float noiseRadius) {
    if (!isAlive()) {
        return;
    }

    const float distSq = (noiseOrigin - position_).lengthSquared();
    if (distSq <= noiseRadius * noiseRadius) {
        targetPosition_ = noiseOrigin;
        alertMemoryTimer_ = 6.5f;
        if (state_ != EnemyState::Chasing) {
            state_ = EnemyState::Investigating;
        }
    }
}

void Enemy::onAlarmTriggered(Vec2 lureWorldPos) {
    if (!isAlive()) {
        return;
    }

    distractedByAlarm_ = true;
    distractionTarget_ = lureWorldPos;
    distractionTimer_ = 60.0f;
    targetPosition_ = lureWorldPos;
    alertMemoryTimer_ = 60.0f;
    sightRange_ = 105.0f;
    state_ = EnemyState::Investigating;
}

void Enemy::takeDamage(float amount, Vec2 knockbackVelocity, const Room& room) {
    if (!isAlive() || amount <= 0.0f) {
        return;
    }

    health_ = std::max(0.0f, health_ - amount);
    hitFlashTimer_ = kHitFlashDuration;
    knockbackVelocity_ = knockbackVelocity;

    if (health_ <= 0.0f) {
        state_ = EnemyState::Dead;
        knockbackVelocity_ = {0.0f, 0.0f};
        attackAnimTimer_ = 0.0f;
        deathAnimTimer_ = kDeathAnimationDuration;
        animationFrame_ = 0;
        return;
    }

    // Immediate small push + alert toward attacker direction
    moveWithCollisions(knockbackVelocity * 0.04f, room);
    if (knockbackVelocity.lengthSquared() > 0.01f) {
        const Vec2 attackerDir = knockbackVelocity.normalized() * -1.0f;
        targetPosition_ = position_ + attackerDir * 140.0f;
        alertMemoryTimer_ = 5.0f;
        if (state_ == EnemyState::Idle) {
            state_ = EnemyState::Investigating;
        }
    }
}

float Enemy::hitFlashRatio() const {
    return std::clamp(hitFlashTimer_ / kHitFlashDuration, 0.0f, 1.0f);
}

EnemyAnimation Enemy::animation() const {
    if (!isAlive()) {
        return EnemyAnimation::Death;
    }
    if (attackAnimTimer_ > 0.0f) {
        return EnemyAnimation::Attack;
    }
    return moving_ ? EnemyAnimation::Walk : EnemyAnimation::Idle;
}

void Enemy::updateDeathAnimation(float deltaSeconds) {
    if (isAlive()) {
        return;
    }
    updateAnimation(deltaSeconds);
}

void Enemy::beginAttackAnimation() {
    attackAnimTimer_ = kAttackAnimationDuration;
    attackVariant_ = (attackVariant_ + 1) % 3;
    animationFrame_ = 0;
}

void Enemy::updateAnimation(float deltaSeconds) {
    if (!isAlive()) {
        moving_ = false;
        movedThisFrame_ = false;
        if (deathAnimTimer_ > 0.0f) {
            deathAnimTimer_ = std::max(0.0f, deathAnimTimer_ - deltaSeconds);
            const float progress = 1.0f - deathAnimTimer_ / kDeathAnimationDuration;
            animationFrame_ =
                std::clamp(static_cast<int>(progress * kAnimationFrameCount),
                           0,
                           kAnimationFrameCount - 1);
        }
        return;
    }

    if (attackAnimTimer_ > 0.0f) {
        attackAnimTimer_ = std::max(0.0f, attackAnimTimer_ - deltaSeconds);
        const float progress = 1.0f - attackAnimTimer_ / kAttackAnimationDuration;
        animationFrame_ = std::clamp(
            static_cast<int>(progress * kAnimationFrameCount), 0, kAnimationFrameCount - 1);
        moving_ = false;
        movedThisFrame_ = false;
        return;
    }

    moving_ = movedThisFrame_;
    if (moving_) {
        walkAnimTimer_ += deltaSeconds;
        while (walkAnimTimer_ >= kWalkFrameDuration) {
            walkAnimTimer_ -= kWalkFrameDuration;
            walkFrame_ = (walkFrame_ + 1) % kAnimationFrameCount;
        }
        animationFrame_ = walkFrame_;
    } else {
        walkFrame_ = 0;
        walkAnimTimer_ = 0.0f;
        animationFrame_ = 0;
    }

    movedThisFrame_ = false;
}

EnemyFacing Enemy::facingFromDirection(Vec2 direction) {
    if (std::abs(direction.x) > std::abs(direction.y)) {
        return direction.x < 0.0f ? EnemyFacing::Left : EnemyFacing::Right;
    }
    return direction.y < 0.0f ? EnemyFacing::Up : EnemyFacing::Down;
}

AABB Enemy::collider() const {
    return colliderAt(position_);
}

AABB Enemy::hitBox() const {
    const float w = visualWidth();
    const float h = visualHeight();
    return AABB{
        position_.x - w * 0.5f,
        position_.y - h + 4.0f,
        w,
        h,
    };
}

AABB Enemy::colliderAt(Vec2 feetPos) {
    return AABB{
        feetPos.x - kColliderWidth * 0.5f,
        feetPos.y - kColliderHeight * 0.5f,
        kColliderWidth,
        kColliderHeight,
    };
}

void Enemy::moveWithCollisions(Vec2 step, const Room& room) {
    const Vec2 startPosition = position_;

    if (std::abs(step.x) > 0.0f) {
        const Vec2 candidateX{position_.x + step.x, position_.y};
        if (!room.collidesWithWalls(colliderAt(candidateX), true)) {
            position_.x = candidateX.x;
        }
    }

    if (std::abs(step.y) > 0.0f) {
        const Vec2 candidateY{position_.x, position_.y + step.y};
        if (!room.collidesWithWalls(colliderAt(candidateY), true)) {
            position_.y = candidateY.y;
        }
    }

    const Vec2 applied = position_ - startPosition;
    if (applied.lengthSquared() > 0.0001f) {
        facing_ = facingFromDirection(applied);
        movedThisFrame_ = true;
    }
}

void Enemy::updateTimersAndKnockback(float deltaSeconds, const Room& room) {
    if (attackTimer_ > 0.0f) {
        attackTimer_ = std::max(0.0f, attackTimer_ - deltaSeconds);
    }
    if (hitFlashTimer_ > 0.0f) {
        hitFlashTimer_ = std::max(0.0f, hitFlashTimer_ - deltaSeconds);
    }
    if (alertMemoryTimer_ > 0.0f) {
        alertMemoryTimer_ = std::max(0.0f, alertMemoryTimer_ - deltaSeconds);
    }

    if (knockbackVelocity_.lengthSquared() > 1.0f) {
        moveWithCollisions(knockbackVelocity_ * deltaSeconds, room);
        const float damp = std::exp(-kKnockbackDamping * deltaSeconds);
        knockbackVelocity_ = knockbackVelocity_ * damp;
    } else {
        knockbackVelocity_ = {0.0f, 0.0f};
    }
}

CommonEnemy::CommonEnemy(Vec2 spawnWorldPos)
    : Enemy(spawnWorldPos) {
    health_ = 70.0f;
    maxHealth_ = 70.0f;
    chaseSpeed_ = 128.0f;
    investigateSpeed_ = 90.0f;
    sightRange_ = 285.0f;
    attackRange_ = 38.0f;
    attackDamage_ = 18.0f;
    attackCooldown_ = 0.95f;
}

void CommonEnemy::update(float deltaSeconds, Player& player, const Room& room) {
    if (!isAlive()) {
        updateDeathAnimation(deltaSeconds);
        return;
    }

    movedThisFrame_ = false;
    updateTimersAndKnockback(deltaSeconds, room);
    idlePhase_ += deltaSeconds * 1.8f;

    if (!player.isAlive() || room.isSafeZoneAt(player.position())) {
        state_ = EnemyState::Idle;
        updateAnimation(deltaSeconds);
        return;
    }

    const Vec2 toPlayer = player.position() - position_;
    const float distToPlayer = toPlayer.length();

    const Vec2 eyeWorld{position_.x, position_.y - 16.0f};
    const Vec2 playerBodyWorld{player.position().x, player.position().y - 16.0f};
    const bool seesPlayer =
        (distToPlayer <= sightRange_) && room.hasLineOfSight(eyeWorld, playerBodyWorld);

    if (seesPlayer) {
        state_ = EnemyState::Chasing;
        targetPosition_ = player.position();
        alertMemoryTimer_ = 4.5f;
    } else if (distractedByAlarm_ && distractionTimer_ > 0.0f) {
        distractionTimer_ = std::max(0.0f, distractionTimer_ - deltaSeconds);
        state_ = EnemyState::Investigating;
        targetPosition_ = distractionTarget_;
        alertMemoryTimer_ = std::max(alertMemoryTimer_, 2.0f);
    } else if (state_ == EnemyState::Chasing) {
        if (alertMemoryTimer_ > 0.0f) {
            state_ = EnemyState::Investigating;
        } else {
            state_ = EnemyState::Idle;
        }
    } else if (state_ == EnemyState::Investigating && alertMemoryTimer_ <= 0.0f) {
        state_ = EnemyState::Idle;
    }

    // Melee bite/claw attack when in contact range
    if (distToPlayer <= attackRange_) {
        if (attackTimer_ <= 0.0f) {
            const Vec2 pushDir = toPlayer.normalized();
            facing_ = facingFromDirection(toPlayer);
            beginAttackAnimation();
            player.takeDamage(attackDamage_, pushDir * 180.0f, room);
            attackTimer_ = attackCooldown_;
        }
        updateAnimation(deltaSeconds);
        return;
    }

    if (state_ == EnemyState::Chasing) {
        const Vec2 dir = toPlayer.normalized();
        moveWithCollisions(dir * (chaseSpeed_ * deltaSeconds), room);
    } else if (state_ == EnemyState::Investigating) {
        const Vec2 toTarget = targetPosition_ - position_;
        if (toTarget.lengthSquared() > 144.0f) {
            const Vec2 dir = toTarget.normalized();
            moveWithCollisions(dir * (investigateSpeed_ * deltaSeconds), room);
        } else {
            // Reached the noise/last-seen point; linger briefly then calm down
            if (alertMemoryTimer_ > 1.2f) {
                alertMemoryTimer_ = 1.2f;
            }
        }
    } else {
        // Subtle idle patrol around spawn point
        const Vec2 patrolPoint{
            homePosition_.x + std::cos(idlePhase_) * 20.0f,
            homePosition_.y + std::sin(idlePhase_ * 0.7f) * 14.0f,
        };
        const Vec2 toPatrol = patrolPoint - position_;
        if (toPatrol.lengthSquared() > 16.0f) {
            moveWithCollisions(toPatrol.normalized() * (28.0f * deltaSeconds), room);
        }
    }

    updateAnimation(deltaSeconds);
}

BossEnemy::BossEnemy(Vec2 spawnWorldPos)
    : Enemy(spawnWorldPos) {
    // Calm / weakened baseline when alarm was NOT triggered (-20% HP vs 200 enraged max)
    health_ = 160.0f;
    maxHealth_ = 160.0f;
    chaseSpeed_ = 112.0f;
    investigateSpeed_ = 78.0f;
    sightRange_ = 215.0f;
    attackRange_ = 46.0f;
    attackDamage_ = 26.0f;
    attackCooldown_ = 1.10f;
}

void BossEnemy::onAlarmTriggered(Vec2 lureWorldPos) {
    (void)lureWorldPos;
    if (!isAlive() || enraged_) {
        return;
    }

    enraged_ = true;
    maxHealth_ = 200.0f;
    health_ = std::min(200.0f, health_ + 40.0f);
    chaseSpeed_ = 145.0f * 1.30f; // +30% speed boost when enraged by the siren
    investigateSpeed_ = 125.0f;
    sightRange_ = 360.0f;
    attackCooldown_ = 0.82f;
}

void BossEnemy::update(float deltaSeconds, Player& player, const Room& room) {
    if (!isAlive()) {
        updateDeathAnimation(deltaSeconds);
        return;
    }

    movedThisFrame_ = false;
    updateTimersAndKnockback(deltaSeconds, room);
    idlePhase_ += deltaSeconds * 1.4f;

    if (!player.isAlive() || room.isSafeZoneAt(player.position())) {
        state_ = EnemyState::Idle;
        updateAnimation(deltaSeconds);
        return;
    }

    const Vec2 toPlayer = player.position() - position_;
    const float distToPlayer = toPlayer.length();

    const Vec2 eyeWorld{position_.x, position_.y - 24.0f};
    const Vec2 playerBodyWorld{player.position().x, player.position().y - 16.0f};
    bool seesPlayer =
        (distToPlayer <= sightRange_) && room.hasLineOfSight(eyeWorld, playerBodyWorld);

    // Enraged Butterfly Effect: immediately detects player upon entering the final sector
    if (enraged_ && !seesPlayer) {
        const RoomZone* bossZone = room.findZoneAt(homePosition_);
        if (bossZone != nullptr && bossZone == room.findZoneAt(player.position())) {
            seesPlayer = true;
        }
    }

    if (seesPlayer) {
        state_ = EnemyState::Chasing;
        targetPosition_ = player.position();
        alertMemoryTimer_ = enraged_ ? 10.0f : 4.5f;
    } else if (state_ == EnemyState::Chasing) {
        if (alertMemoryTimer_ > 0.0f) {
            state_ = EnemyState::Investigating;
        } else {
            state_ = EnemyState::Idle;
        }
    } else if (state_ == EnemyState::Investigating && alertMemoryTimer_ <= 0.0f) {
        state_ = EnemyState::Idle;
    }

    if (distToPlayer <= attackRange_) {
        if (attackTimer_ <= 0.0f) {
            const Vec2 pushDir = toPlayer.normalized();
            facing_ = facingFromDirection(toPlayer);
            beginAttackAnimation();
            player.takeDamage(attackDamage_, pushDir * 230.0f, room);
            attackTimer_ = attackCooldown_;
        }
        updateAnimation(deltaSeconds);
        return;
    }

    if (state_ == EnemyState::Chasing) {
        const Vec2 dir = toPlayer.normalized();
        moveWithCollisions(dir * (chaseSpeed_ * deltaSeconds), room);
    } else if (state_ == EnemyState::Investigating) {
        const Vec2 toTarget = targetPosition_ - position_;
        if (toTarget.lengthSquared() > 144.0f) {
            const Vec2 dir = toTarget.normalized();
            moveWithCollisions(dir * (investigateSpeed_ * deltaSeconds), room);
        } else if (alertMemoryTimer_ > 1.2f) {
            alertMemoryTimer_ = 1.2f;
        }
    } else {
        const Vec2 patrolPoint{
            homePosition_.x + std::cos(idlePhase_) * 24.0f,
            homePosition_.y + std::sin(idlePhase_ * 0.6f) * 18.0f,
        };
        const Vec2 toPatrol = patrolPoint - position_;
        if (toPatrol.lengthSquared() > 16.0f) {
            moveWithCollisions(toPatrol.normalized() * (24.0f * deltaSeconds), room);
        }
    }

    updateAnimation(deltaSeconds);
}

} // namespace hackathon
