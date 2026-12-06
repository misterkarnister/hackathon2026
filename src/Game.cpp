#include "Game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace hackathon {

namespace {
// Per-frame durations for the pact transformation. The build-up is quick, the
// culmination holds, and a short afterglow lets the energy dissipate before the
// player regains control.
constexpr std::array<float, 4> kHexTransformationFrameDurations{
    0.30f, 0.22f, 0.22f, 0.60f};
constexpr float kHexTransformationAfterglowDuration = 0.30f;
constexpr float kItemPickupRadius = 52.0f;
constexpr float kNotePickupRadius = 52.0f;
constexpr float kPosterInteractRadius = 96.0f;
constexpr float kInteractiveRadius = 68.0f;
constexpr float kDoorInteractRadius = 68.0f;
constexpr float kMeleeCooldownSeconds = 0.42f;
constexpr float kPistolCooldownSeconds = 0.32f;
constexpr float kMeleeRustleRadius = 55.0f;
constexpr float kPistolNoiseRadius = 560.0f;
constexpr float kGlassNoiseRadius = 300.0f;
constexpr float kGlassStepCooldown = 2.0f;
constexpr float kGlassDamage = 10.0f;
constexpr float kEcholocationInterval = 3.0f;
constexpr float kEcholocationDuration = 1.8f;
constexpr float kEcholocationMaxRadius = 768.0f;
constexpr float kBasePistolReloadSeconds = 0.90f;
constexpr float kSixthSenseInterval = 1.45f;

std::uint32_t nextRandom(std::uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}
} // namespace

Game::~Game() {
    shutdown();
}

bool Game::init(const char* title, int width, int height) {
    if (window_ != nullptr || renderer_ != nullptr) {
        std::fprintf(stderr, "Game::init called twice\n");
        return false;
    }

    if (!sdl_.init()) {
        return false;
    }

    window_ = SDL_CreateWindow(title, width, height,
                               SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (window_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        shutdown();
        return false;
    }

    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (renderer_ == nullptr) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        shutdown();
        return false;
    }

    if (!SDL_SetRenderVSync(renderer_, 1)) {
        std::fprintf(stderr, "Warning: SDL_SetRenderVSync failed: %s\n", SDL_GetError());
    }

    if (!assets_.init(renderer_)) {
        shutdown();
        return false;
    }

    assets_.loadAll();

    audio_.init();
    audio_.loadSound("step", assets_.resolvePathUtf8("audio/step.wav"));
    audio_.loadSound("hex_accepted", assets_.resolvePathUtf8("audio/hex_accepted.wav"));
    audio_.loadSound("alarm", assets_.resolvePathUtf8("audio/alarm.wav"));
    audio_.loadSound("keypad", assets_.resolvePathUtf8("audio/keypad.wav"));
    audio_.loadSound("door_open", assets_.resolvePathUtf8("audio/door_open.wav"));
    audio_.loadSound("knife_attack", assets_.resolvePathUtf8("audio/knife_attack.wav"));
    audio_.loadSound("gunshot", assets_.resolvePathUtf8("audio/gunshot.wav"));
    audio_.loadSound("player_damage_taken",
                     assets_.resolvePathUtf8("audio/player_damage_taken.wav"));
    audio_.loadSound("player_dead", assets_.resolvePathUtf8("audio/player_dead.wav"));
    audio_.loadSound("monster_dead", assets_.resolvePathUtf8("audio/monster_dead.wav"));
    audio_.loadSound("boss_dead", assets_.resolvePathUtf8("audio/boss_dead.mp3"));
    audio_.loadSound("item_pickup", assets_.resolvePathUtf8("audio/item_pickup.mp3"));
    audio_.loadSound("read_note", assets_.resolvePathUtf8("audio/read_note.mp3"));
    audio_.loadSound("glass_shatter", assets_.resolvePathUtf8("audio/glass_shatter.ogg"));
    audio_.loadSound("sixth_sense", assets_.resolvePathUtf8("audio/sixth_sense.wav"));
    audio_.loadMusic("music_bg", assets_.resolvePathUtf8("audio/bg.mp3"));
    audio_.loadMusic("music_monster", assets_.resolvePathUtf8("audio/monster.mp3"));
    audio_.loadMusic("music_boss", assets_.resolvePathUtf8("audio/boss.mp3"));
    audio_.loadMusic("music_hex", assets_.resolvePathUtf8("audio/hex_loop.wav"));
    audio_.playMusic("music_bg", 0.55f);

    if (!renderer25d_.init(renderer_)) {
        shutdown();
        return false;
    }

    hexSystem_.loadCatalog(assets_.resolvePath("data/hexes.txt"));
    notebook_.loadCatalog(assets_.resolvePath("data/notes.txt"));

    if (!loadWorldMap()) {
        shutdown();
        return false;
    }

    ui_.showMainMenu();
    timer_.start();
    running_ = true;
    return true;
}

bool Game::loadWorldMap() {
    const auto mapPath = assets_.resolvePath("data/world_map.txt");
    if (!worldMap_.loadFromFile("world_map", mapPath)) {
        std::fprintf(stderr, "[Game] Falling back to emergency generated map\n");
        worldMap_.buildFallbackRoom("world_map");
    }

    player_.setPosition(worldMap_.defaultSpawnWorld());
    player_.recalculateHexEffects(hexSystem_);
    worldMap_.updateVisitedZones(player_.position());
    renderer25d_.clearFogOfWar();
    renderer25d_.snapCamera(player_.position());

    SDL_SetWindowTitle(window_, "Wszystko ma swoja cene");
    return true;
}

void Game::restartRun() {
    player_.reset();
    hexSystem_.resetActiveHexes();
    notebook_.resetCollected();
    ui_.resetForNewRun(false);

    meleeSlashes_.clear();
    bulletTracers_.clear();
    noiseRings_.clear();
    sixthSensePulses_.clear();
    echolocationPulses_.clear();
    transformationVfx_ = HexTransformationVfx{};
    transformationHexId_.clear();
    transformationAltar_ = nullptr;
    transformationAltarPosition_ = Vec2{};
    transformationPactActivated_ = false;
    player_.setMovementLocked(false);
    echolocationTimer_ = 0.0f;
    echolocationActiveLast_ = false;
    sixthSenseSoundCooldown_ = 0.0f;
    activeWorldPrompt_.reset();
    transientPromptTimer_ = 0.0f;
    stepSoundTimer_ = 0.0f;
    monsterMusicTimer_ = 0.0f;
    playerAliveLastFrame_ = true;
    lastSelectedSlot_ = 0;

    eventQueue_.clear();
    glassCooldowns_.clear();
    lastPlayerTileKey_ = -1;
    departmentKeyEventFired_ = false;

    loadWorldMap();
    audio_.stopOverlayMusic();
    audio_.playMusic("music_bg", 0.55f);
}

void Game::run() {
    while (running_) {
        const double deltaSeconds = timer_.beginFrame();
        pollEvents();
        if (!running_) {
            break;
        }
        update(deltaSeconds);
        render();
    }
}

void Game::shutdown() {
    running_ = false;
    timer_.stop();
    meleeSlashes_.clear();
    bulletTracers_.clear();
    noiseRings_.clear();
    sixthSensePulses_.clear();
    renderer25d_.shutdown();
    audio_.shutdown();
    assets_.shutdown();

    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
        renderer_ = nullptr;
    }

    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }

    sdl_.shutdown();
}

void Game::pollEvents() {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        handleEvent(event);
    }
}

void Game::handleEvent(const SDL_Event& event) {
    if (event.type == SDL_EVENT_QUIT ||
        event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        running_ = false;
        return;
    }

    if (event.type == SDL_EVENT_MOUSE_MOTION) {
        float renderX = event.motion.x;
        float renderY = event.motion.y;
        if (renderer_ != nullptr) {
            SDL_RenderCoordinatesFromWindow(
                renderer_, event.motion.x, event.motion.y, &renderX, &renderY);
        }
        mouseRenderPos_ = Vec2{renderX, renderY};
    }

    if (ui_.isBlockingGameplay()) {
        const UiMode modeBefore = ui_.mode();
        ui_.handleEvent(event, renderer_, player_, worldMap_, hexSystem_, notebook_, audio_);
        if (const auto selection = ui_.consumeHexSelectionRequest();
            selection.has_value()) {
            transformationVfx_ = HexTransformationVfx{true, 1};
            transformationVfx_.frameElapsedSeconds = 0.0f;
            transformationVfx_.afterglow = false;
            transformationVfx_.afterglowProgress = 0.0f;
            transformationHexId_ = selection->hexId;
            transformationAltar_ = selection->altar;
            transformationAltarPosition_ = selection->altarPosition;
            transformationPactActivated_ = false;
            transformationVfx_.altarPositionWorld = selection->altarPosition;
            transformationVfx_.playerPositionWorld = player_.position();
            transformationVfx_.elapsedSeconds = 0.0f;
            player_.setMovementLocked(true);
            renderer25d_.triggerCameraShake(2.0f, 0.30f);
        }

        // Leaving the title screen hands the camera back to the player so the
        // help card and gameplay start from the usual viewpoint.
        if (modeBefore == UiMode::MainMenu && ui_.mode() != UiMode::MainMenu) {
            renderer25d_.snapCamera(player_.position());
        }
        Vec2 alarmWavePos{};
        if (ui_.consumeAlarmActivatedWave(alarmWavePos)) {
            noiseRings_.push_back(NoiseRingVfx{alarmWavePos, 920.0f, 1.15f, 1.15f});
            transientPromptText_ = "[SYRENA URUCHOMIONA!]";
            transientPromptPos_ = alarmWavePos;
            transientPromptTimer_ = 2.2f;
        }
        if (ui_.consumeQuitRequest()) {
            running_ = false;
            return;
        }
        if (ui_.consumeRestartRequest()) {
            restartRun();
            return;
        }
        return;
    }

    if (transformationVfx_.active) {
        return;
    }

    switch (event.type) {
        case SDL_EVENT_KEY_DOWN: {
            if (event.key.key == SDLK_ESCAPE) {
                running_ = false;
                break;
            }
            if (event.key.repeat) {
                break;
            }

            if (!player_.isAlive()) {
                if (event.key.key == SDLK_R) {
                    restartRun();
                }
                break;
            }

            if (event.key.key == SDLK_TAB) {
                ui_.togglePauseMenu();
            } else if (event.key.key == SDLK_E) {
                handleInteractKey();
            } else if (event.key.key == SDLK_R) {
                if (!player_.isReloading() && player_.inventory().hasPistol()) {
                    player_.startPistolReload(
                        kBasePistolReloadSeconds *
                        player_.hexBonuses().pistolReloadMultiplier);
                }
            } else if (event.key.key >= SDLK_1 && event.key.key <= SDLK_6) {
                const std::size_t idx =
                    static_cast<std::size_t>(event.key.key - SDLK_1);
                lastSelectedSlot_ = idx;
                std::string feedback;
                player_.inventory().equipOrUseSlot(idx, player_, feedback);
            }
            break;
        }

        case SDL_EVENT_MOUSE_WHEEL: {
            if (player_.isAlive() && std::abs(event.wheel.y) > 0.01f) {
                player_.inventory().cycleWeaponSlots(event.wheel.y > 0.0f ? -1 : 1);
                if (const auto eq = player_.inventory().equippedSlot(); eq.has_value()) {
                    lastSelectedSlot_ = *eq;
                }
            }
            break;
        }

        case SDL_EVENT_MOUSE_BUTTON_DOWN: {
            if (event.button.button == SDL_BUTTON_LEFT && player_.isAlive()) {
                float renderX = event.button.x;
                float renderY = event.button.y;
                if (renderer_ != nullptr) {
                    SDL_RenderCoordinatesFromWindow(
                        renderer_, event.button.x, event.button.y, &renderX, &renderY);
                }
                mouseRenderPos_ = Vec2{renderX, renderY};
                player_.updateAim(renderer25d_.screenToWorld(mouseRenderPos_));
                performPrimaryAttack();
            }
            break;
        }

        default:
            break;
    }
}

void Game::handleInteractKey() {
    if (!player_.isAlive()) {
        return;
    }

    // 1. Closed physical doors (unlock with key or report keypad requirement)
    if (WorldDoor* door =
            worldMap_.findNearestClosedDoor(player_.position(), kDoorInteractRadius);
        door != nullptr) {
        const Vec2 doorWorld = worldMap_.tileCenterWorld(door->tileX, door->tileY);
        if (door->lockType == DoorLockType::Key) {
            if (player_.inventory().hasKey(door->requiredKeyId)) {
                door->open = true;
                audio_.playSfx("door_open", 0.96f);
                transientPromptText_ = "[Drzwi otwarte]";
                transientPromptPos_ = doorWorld;
                transientPromptTimer_ = 1.4f;
            } else {
                transientPromptText_ = "[Wymagany klucz]";
                transientPromptPos_ = doorWorld;
                transientPromptTimer_ = 1.6f;
            }
            return;
        }
        if (door->lockType == DoorLockType::CodePuzzle) {
            transientPromptText_ = "[Uzyj zamka szyfrowego obok]";
            transientPromptPos_ = doorWorld;
            transientPromptTimer_ = 1.6f;
            return;
        }
    }

    // 2. Interactive props (Chest, Single-Hex Altar, Keypad Puzzle)
    if (InteractiveObject* prop =
            worldMap_.findNearestInteractiveMutable(player_.position(), kInteractiveRadius);
        prop != nullptr) {
        switch (prop->kind) {
            case InteractiveKind::Chest:
                audio_.playSfx("door_open", 0.85f);
                ui_.openChestStorage();
                return;
            case InteractiveKind::HexAltar:
                if (!prop->used) {
                    ui_.openHexAltar(prop);
                }
                return;
            case InteractiveKind::Keypad:
                ui_.openKeypadPuzzle(prop);
                return;
            case InteractiveKind::AlarmTerminal:
                if (!prop->used && !worldMap_.alarmTriggered()) {
                    ui_.openAlarmChoice(prop);
                }
                return;
            case InteractiveKind::ExitDoor:
                ui_.openEndingScreen();
                return;
        }
    }

    // 3. Wall posters/inscriptions -> inspection window (not a Notebook entry)
    if (const WallPoster* poster =
            worldMap_.findNearestPoster(player_.position(), kPosterInteractRadius);
        poster != nullptr) {
        const Vec2 posterPos = poster->position;
        const std::string posterId = poster->id;
        queueGameplayEvent(GameplayEvent::poster(posterPos, posterId));
        dispatchGameplayEvents();
        ui_.openDocumentInspect(notebook_, posterId);
        return;
    }

    // 4. Collectible lore notes -> adds to Notebook and opens Notebook tab for reading
    if (const auto noteIdx =
            worldMap_.findNearestGroundNote(player_.position(), kNotePickupRadius);
        noteIdx.has_value()) {
        const std::string noteId = worldMap_.takeGroundNote(*noteIdx);
        notebook_.collectNote(noteId);
        audio_.playSfx("read_note", 0.85f);
        ui_.openPauseMenuOnTab(MenuTab::Notebook);
        return;
    }

    // 5. Ground items
    if (const auto nearestIdx =
            worldMap_.findNearestGroundItem(player_.position(), kItemPickupRadius);
        nearestIdx.has_value()) {
        const Vec2 itemPos = worldMap_.groundItems()[*nearestIdx].position;
        ItemInstance& candidate =
            const_cast<ItemInstance&>(worldMap_.groundItems()[*nearestIdx].item);
        const std::string pickedKeyId = candidate.keyId;
        if (player_.inventory().transferIn(candidate)) {
            (void)worldMap_.takeGroundItem(*nearestIdx);
            audio_.playSfx("item_pickup", 0.95f);
            if (!pickedKeyId.empty()) {
                queueGameplayEvent(GameplayEvent::key(itemPos, pickedKeyId));
            }
            if (const auto eq = player_.inventory().equippedSlot(); eq.has_value()) {
                lastSelectedSlot_ = *eq;
            }
        } else {
            transientPromptText_ = "[Pelny ekwipunek - TAB]";
            transientPromptPos_ = itemPos;
            transientPromptTimer_ = 1.6f;
        }
    }
}

void Game::performPrimaryAttack() {
    if (!player_.canAttack()) {
        return;
    }

    const ItemInstance* weapon = player_.inventory().equippedItem();
    if (weapon == nullptr) {
        return;
    }

    const ItemInstance weaponCopy = *weapon;
    if (weaponCopy.type == ItemType::MeleeWeapon) {
        performMeleeAttack(weaponCopy);
    } else if (weaponCopy.type == ItemType::Pistol) {
        performPistolAttack(weaponCopy);
    }
}

void Game::performMeleeAttack(const ItemInstance& weapon) {
    player_.startAttackCooldown(kMeleeCooldownSeconds);
    player_.startAttackAnimation(
        Player::AttackAnimation::Melee, player_.aimDirection(), kMeleeCooldownSeconds);
    audio_.playSfx("knife_attack", 0.80f);

    const Vec2 attackOrigin{player_.position().x, player_.position().y - 18.0f};
    const Vec2 aimDir = player_.aimDirection();

    meleeSlashes_.push_back(MeleeSlashVfx{
        attackOrigin,
        player_.aimAngleRadians(),
        weapon.range,
        0.16f,
        0.16f,
    });

    worldMap_.emitNoise(player_.position(), kMeleeRustleRadius);

    constexpr float kCosHalfArc = 0.52f;
    bool hitAnyEnemy = false;
    int killsCount = 0;

    const float effectiveDamage =
        weapon.damage * player_.hexBonuses().meleeDamageMultiplier;

    for (auto& enemyPtr : worldMap_.enemies()) {
        if (enemyPtr == nullptr || !enemyPtr->isAlive()) {
            continue;
        }

        const Vec2 toEnemy = enemyPtr->position() - player_.position();
        const float dist = toEnemy.length();
        if (dist > weapon.range + 14.0f) {
            continue;
        }

        const Vec2 dirToEnemy = toEnemy.normalized();
        const float cosAngle = aimDir.x * dirToEnemy.x + aimDir.y * dirToEnemy.y;
        if (dist > 28.0f && cosAngle < kCosHalfArc) {
            continue;
        }

        const Vec2 playerCheck{player_.position().x, player_.position().y - 16.0f};
        const Vec2 enemyCheck{enemyPtr->position().x, enemyPtr->position().y - 16.0f};
        if (!worldMap_.hasLineOfSight(playerCheck, enemyCheck)) {
            continue;
        }

        enemyPtr->takeDamage(effectiveDamage, aimDir * 240.0f, worldMap_);
        hitAnyEnemy = true;
        if (!enemyPtr->isAlive()) {
            ++killsCount;
            audio_.playSfx(enemyPtr->isBoss() ? "boss_dead" : "monster_dead",
                           enemyPtr->isBoss() ? 0.90f : 0.72f);
        }
    }

    if (killsCount > 0 && player_.hexBonuses().healOnKill > 0.0f) {
        player_.heal(player_.hexBonuses().healOnKill * static_cast<float>(killsCount));
    }

    if (hitAnyEnemy && player_.shouldConsumeMeleeDurability()) {
        bool broken = false;
        player_.inventory().damageEquippedMelee(broken);
    }
}

void Game::performPistolAttack(const ItemInstance& weapon) {
    if (!player_.inventory().consumeEquippedPistolAmmo()) {
        transientPromptText_ = "[Pusto - R przeladuj]";
        transientPromptPos_ = player_.position();
        transientPromptTimer_ = 1.2f;
        return;
    }

    player_.startAttackCooldown(kPistolCooldownSeconds);
    player_.startAttackAnimation(
        Player::AttackAnimation::Pistol, player_.aimDirection(), kPistolCooldownSeconds);
    audio_.playSfx("gunshot", 0.855f);

    const Vec2 shotOrigin = player_.flashlightOriginWorld();
    const Vec2 aimDir = player_.aimDirection();
    const float wallDist =
        worldMap_.raycastWallDistance(shotOrigin, aimDir, weapon.range);

    float closestHitDist = wallDist;
    Enemy* hitEnemy = nullptr;
    constexpr float kEnemyHitRadius = 21.0f;

    for (auto& enemyPtr : worldMap_.enemies()) {
        if (enemyPtr == nullptr || !enemyPtr->isAlive()) {
            continue;
        }

        const Vec2 enemyCenter{
            enemyPtr->position().x,
            enemyPtr->position().y - 22.0f,
        };
        const Vec2 rel = enemyCenter - shotOrigin;
        const float proj = rel.x * aimDir.x + rel.y * aimDir.y;
        if (proj < 0.0f || proj > closestHitDist) {
            continue;
        }

        const float perpSq = rel.lengthSquared() - proj * proj;
        if (perpSq <= kEnemyHitRadius * kEnemyHitRadius) {
            closestHitDist = proj;
            hitEnemy = enemyPtr.get();
        }
    }

    if (hitEnemy != nullptr) {
        const float effectiveDmg =
            weapon.damage * player_.hexBonuses().pistolDamageMultiplier;
        hitEnemy->takeDamage(effectiveDmg, aimDir * 310.0f, worldMap_);
        if (!hitEnemy->isAlive()) {
            audio_.playSfx(hitEnemy->isBoss() ? "boss_dead" : "monster_dead",
                           hitEnemy->isBoss() ? 0.90f : 0.72f);
            if (player_.hexBonuses().healOnKill > 0.0f) {
                player_.heal(player_.hexBonuses().healOnKill);
            }
        }
    }

    const Vec2 shotEnd = shotOrigin + aimDir * closestHitDist;
    bulletTracers_.push_back(BulletTracerVfx{
        shotOrigin,
        shotEnd,
        0.14f,
        0.14f,
    });

    const float effectiveNoise =
        kPistolNoiseRadius * player_.hexBonuses().pistolNoiseMultiplier;
    worldMap_.emitNoise(player_.position(), effectiveNoise);
    noiseRings_.push_back(NoiseRingVfx{
        player_.position(),
        effectiveNoise,
        0.65f,
        0.65f,
    });
}

void Game::updateMousePosition() {
    if (renderer_ == nullptr) {
        return;
    }
    float winX = 0.0f;
    float winY = 0.0f;
    SDL_GetMouseState(&winX, &winY);

    float renderX = winX;
    float renderY = winY;
    SDL_RenderCoordinatesFromWindow(renderer_, winX, winY, &renderX, &renderY);
    mouseRenderPos_ = Vec2{renderX, renderY};
}

void Game::updateEcholocation(float dt) {
    const bool active = player_.hexBonuses().echolocationActive;

    if (!active) {
        echolocationActiveLast_ = false;
        echolocationTimer_ = 0.0f;
        echolocationPulses_.clear();
        return;
    }

    if (!echolocationActiveLast_) {
        echolocationPulses_.push_back(EcholocationPulseVfx{
            player_.position(),
            kEcholocationMaxRadius,
            kEcholocationDuration,
            kEcholocationDuration,
        });
        echolocationTimer_ = kEcholocationInterval;
        echolocationActiveLast_ = true;
        return;
    }

    echolocationTimer_ -= dt;
    if (echolocationTimer_ <= 0.0f) {
        echolocationPulses_.push_back(EcholocationPulseVfx{
            player_.position(),
            kEcholocationMaxRadius,
            kEcholocationDuration,
            kEcholocationDuration,
        });
        echolocationTimer_ = kEcholocationInterval;
    }
}

void Game::updateVfx(float dt) {
    for (auto& slash : meleeSlashes_) {
        slash.timer -= dt;
    }
    std::erase_if(meleeSlashes_, [](const MeleeSlashVfx& v) { return v.timer <= 0.0f; });

    for (auto& tracer : bulletTracers_) {
        tracer.timer -= dt;
    }
    std::erase_if(bulletTracers_,
                  [](const BulletTracerVfx& v) { return v.timer <= 0.0f; });

    for (auto& ring : noiseRings_) {
        ring.timer -= dt;
    }
    std::erase_if(noiseRings_, [](const NoiseRingVfx& v) { return v.timer <= 0.0f; });

    for (auto& pulse : sixthSensePulses_) {
        pulse.timer -= dt;
    }
    std::erase_if(sixthSensePulses_,
                  [](const SixthSensePulseVfx& p) { return p.timer <= 0.0f; });

    for (auto& pulse : echolocationPulses_) {
        pulse.timer -= dt;
    }
    std::erase_if(echolocationPulses_,
                  [](const EcholocationPulseVfx& p) { return p.timer <= 0.0f; });

    if (transientPromptTimer_ > 0.0f) {
        transientPromptTimer_ = std::max(0.0f, transientPromptTimer_ - dt);
    }
}

void Game::updateGlassTraps(float dt) {
    for (auto it = glassCooldowns_.begin(); it != glassCooldowns_.end();) {
        it->second -= dt;
        if (it->second <= 0.0f) {
            it = glassCooldowns_.erase(it);
        } else {
            ++it;
        }
    }

    if (!player_.isAlive()) {
        lastPlayerTileKey_ = -1;
        return;
    }

    const int tx = static_cast<int>(
        std::floor(player_.position().x / Room::kTileSize));
    const int ty = static_cast<int>(
        std::floor(player_.position().y / Room::kTileSize));
    const int tileKey = ty * worldMap_.width() + tx;
    bool enteredNewTile = false;

    if (tileKey != lastPlayerTileKey_) {
        // Leaving a glass tile ends its cooldown. Re-entering must deal damage
        // again, while moving inside the same tile must not.
        glassCooldowns_.erase(lastPlayerTileKey_);
        lastPlayerTileKey_ = tileKey;
        enteredNewTile = true;
    }

    // Pakt Wypalonych Zyl: complete immunity to broken glass (noise and damage).
    if (player_.hexBonuses().glassImmune) {
        return;
    }

    if (!enteredNewTile) {
        return;
    }

    if (glassCooldowns_.find(tileKey) != glassCooldowns_.end()) {
        return;
    }

    bool hasBrokenGlass = false;
    for (const auto& decal : worldMap_.decals()) {
        if (decal.kind == DecalKind::BrokenGlass && decal.tileX == tx &&
            decal.tileY == ty) {
            hasBrokenGlass = true;
            break;
        }
    }
    if (!hasBrokenGlass) {
        return;
    }

    glassCooldowns_[tileKey] = kGlassStepCooldown;
    queueGameplayEvent(GameplayEvent::glass(
        worldMap_.tileCenterWorld(tx, ty), kGlassNoiseRadius));
}

void Game::queueGameplayEvent(GameplayEvent event) {
    eventQueue_.push_back(std::move(event));
}

void Game::dispatchGameplayEvents() {
    for (const auto& event : eventQueue_) {
        switch (event.type) {
            case GameplayEventType::GlassStepped:
                handleGlassStep(event);
                break;
            case GameplayEventType::KeyPickedUp:
                handleKeyPickedUp(event);
                break;
            case GameplayEventType::PosterRead:
                handlePosterRead(event);
                break;
        }
    }
    eventQueue_.clear();
}

void Game::handleGlassStep(const GameplayEvent& event) {
    if (player_.hexBonuses().glassImmune) {
        return;
    }

    worldMap_.emitNoise(event.position, event.radius, true);
    noiseRings_.push_back(NoiseRingVfx{
        event.position,
        event.radius,
        0.45f,
        0.45f,
    });
    player_.takeDamage(kGlassDamage, Vec2{0.0f, 0.0f}, worldMap_);
    transientPromptText_ = "[Szklo peka! Skaleczenie -10 HP]";
    transientPromptPos_ = event.position;
    transientPromptTimer_ = 1.4f;
    onGlassStep(event.position);
}

void Game::handleKeyPickedUp(const GameplayEvent& event) {
    if (event.subjectId != "klucz_oddzial" || departmentKeyEventFired_) {
        return;
    }
    departmentKeyEventFired_ = true;

    const int spawned = worldMap_.spawnEnemiesInZone(
        "zone_reception", "common", 2, player_.position(), 220.0f);
    if (spawned > 0) {
        transientPromptText_ = "[W oddali otwiera sie sluza... slyszysz kroki]";
        transientPromptPos_ = player_.position();
        transientPromptTimer_ = 2.5f;
        renderer25d_.triggerCameraShake(5.0f, 0.5f);
    }
    onDepartmentKeyPickedUp(event.subjectId);
}

void Game::handlePosterRead(const GameplayEvent& event) {
    onPosterRead(event.subjectId);
}

void Game::onGlassStep(Vec2 position) {
    (void)position;
    audio_.playSfx("hurt", 0.55f);
    audio_.playSfx("glass_shatter", 0.64f);
}

void Game::onDepartmentKeyPickedUp(const std::string& keyId) {
    (void)keyId;
    // TODO(audio): distant bulkhead metal + approaching footsteps.
}

void Game::onPosterRead(const std::string& posterId) {
    (void)posterId;
    // TODO(audio): paper rustle.
}

void Game::updateSixthSense(float dt) {
    if (sixthSenseSoundCooldown_ > 0.0f) {
        sixthSenseSoundCooldown_ = std::max(0.0f, sixthSenseSoundCooldown_ - dt);
    }

    if (!player_.isAlive()) {
        return;
    }

    // If a Hex disabled Sixth Sense completely, no circles appear
    if (player_.senses().sixthSenseDisabled) {
        sixthSensePulses_.clear();
        return;
    }

    sixthSenseTimer_ -= dt;
    if (sixthSenseTimer_ > 0.0f) {
        return;
    }
    sixthSenseTimer_ = kSixthSenseInterval;

    const float maxRange = player_.senses().sixthSenseRange;
    const float maxRangeSq = maxRange * maxRange;

    // Emit pulsing circles from enemies located OUTSIDE the flashlight cone
    bool enemyPulseCreated = false;
    for (const auto& enemyPtr : worldMap_.enemies()) {
        if (enemyPtr == nullptr || !enemyPtr->isAlive()) {
            continue;
        }
        const float distSq = (enemyPtr->position() - player_.position()).lengthSquared();
        if (distSq > maxRangeSq) {
            continue;
        }

        const bool throughWalls =
            player_.hexBonuses().sixthSenseThroughWalls;
        if (throughWalls ||
            !Renderer25D::isPointInFlashlightCone(
                worldMap_, player_, enemyPtr->position())) {
            sixthSensePulses_.push_back(SixthSensePulseVfx{
                enemyPtr->position(),
                58.0f,
                1.30f,
                1.30f,
            });
            enemyPulseCreated = true;
        }
    }

    // Cue only for real enemy pings, and only once the previous cue finished so
    // rapid pings do not stack on top of each other.
    if (enemyPulseCreated && sixthSenseSoundCooldown_ <= 0.0f) {
        audio_.playSfx("sixth_sense", 0.70f);
        sixthSenseSoundCooldown_ =
            std::max(audio_.soundDurationSeconds("sixth_sense"), 0.10f);
    }

    // Hallucination debuff: spawn false pulses at random dark floor locations
    if (player_.senses().sixthSenseHallucinations) {
        const int baseTx = static_cast<int>(player_.position().x / Room::kTileSize);
        const int baseTy = static_cast<int>(player_.position().y / Room::kTileSize);
        for (int attempt = 0; attempt < 10; ++attempt) {
            const int offsetX =
                static_cast<int>(nextRandom(rngState_) % 11u) - 5;
            const int offsetY =
                static_cast<int>(nextRandom(rngState_) % 11u) - 5;
            const int rx = baseTx + offsetX;
            const int ry = baseTy + offsetY;
            if (worldMap_.tileAt(rx, ry) != TileType::Floor) {
                continue;
            }
            const Vec2 fakePos = worldMap_.tileCenterWorld(rx, ry);
            const float dSq = (fakePos - player_.position()).lengthSquared();
            if (dSq > 110.0f * 110.0f && dSq <= maxRangeSq &&
                !Renderer25D::isPointInFlashlightCone(worldMap_, player_, fakePos)) {
                sixthSensePulses_.push_back(SixthSensePulseVfx{
                    fakePos,
                    58.0f,
                    1.30f,
                    1.30f,
                });
                break;
            }
        }
    }
}

void Game::updateWorldPrompt() {
    activeWorldPrompt_.reset();
    if (!player_.isAlive()) {
        return;
    }

    if (transientPromptTimer_ > 0.0f) {
        activeWorldPrompt_ = WorldPrompt{transientPromptPos_, transientPromptText_};
        return;
    }

    if (const WorldDoor* door =
            worldMap_.findNearestClosedDoor(player_.position(), kDoorInteractRadius);
        door != nullptr) {
        const Vec2 doorPos = worldMap_.tileCenterWorld(door->tileX, door->tileY);
        if (door->lockType == DoorLockType::Key) {
            if (player_.inventory().hasKey(door->requiredKeyId)) {
                activeWorldPrompt_ = WorldPrompt{doorPos, "[E] Otworz kluczem"};
            } else {
                activeWorldPrompt_ = WorldPrompt{
                    doorPos,
                    door->lockHint.empty() ? "[Zamkniete]" : ("[" + door->lockHint + "]"),
                };
            }
        } else if (door->lockType == DoorLockType::CodePuzzle) {
            activeWorldPrompt_ = WorldPrompt{doorPos, "[Zamkniete kodem]"};
        }
        return;
    }

    if (const InteractiveObject* prop =
            worldMap_.findNearestInteractive(player_.position(), kInteractiveRadius);
        prop != nullptr) {
        if (prop->kind == InteractiveKind::Chest) {
            activeWorldPrompt_ = WorldPrompt{prop->position, "[E] Skrzynia"};
        } else if (prop->kind == InteractiveKind::HexAltar && !prop->used) {
            activeWorldPrompt_ = WorldPrompt{prop->position, "[E] Oltarz Hexu"};
        } else if (prop->kind == InteractiveKind::Keypad) {
            activeWorldPrompt_ = WorldPrompt{
                prop->position,
                prop->solved ? "[Zamek otwarty]" : "[E] Zamek Szyfrowy",
            };
        } else if (prop->kind == InteractiveKind::AlarmTerminal) {
            activeWorldPrompt_ = WorldPrompt{
                prop->position,
                prop->used ? "[Syrena aktywna]" : "[E] Terminal Alarmowy",
            };
        } else if (prop->kind == InteractiveKind::ExitDoor) {
            activeWorldPrompt_ = WorldPrompt{prop->position, "[E] Wyjscie Ewakuacyjne"};
        }
        return;
    }

    if (const WallPoster* poster =
            worldMap_.findNearestPoster(player_.position(), kPosterInteractRadius);
        poster != nullptr) {
        activeWorldPrompt_ = WorldPrompt{
            poster->position,
            poster->style == PosterStyle::Paper ? "[E] Plakat" : "[E] Zbadaj",
        };
        return;
    }

    if (const auto noteIdx =
            worldMap_.findNearestGroundNote(player_.position(), kNotePickupRadius);
        noteIdx.has_value()) {
        activeWorldPrompt_ =
            WorldPrompt{worldMap_.groundNotes()[*noteIdx].position, "[E] Notatka"};
        return;
    }

    if (const auto itemIdx =
            worldMap_.findNearestGroundItem(player_.position(), kItemPickupRadius);
        itemIdx.has_value()) {
        const auto& gItem = worldMap_.groundItems()[*itemIdx];
        activeWorldPrompt_ = WorldPrompt{gItem.position, "[E] " + gItem.item.name};
    }
}

void Game::updateMusic(float dt) {
    // Any lingering hex-altar overlay is done once normal gameplay resumes; this
    // also resumes the previously playing track where it left off.
    audio_.stopOverlayMusic();

    if (monsterMusicTimer_ > 0.0f) {
        monsterMusicTimer_ = std::max(0.0f, monsterMusicTimer_ - dt);
    }

    const bool playerAlive = player_.isAlive();
    const RoomZone* playerZone =
        playerAlive ? worldMap_.findZoneAt(player_.position()) : nullptr;

    bool bossFight = false;
    bool monsterThreat = false;
    constexpr float kMonsterMusicHoldSeconds = 2.0f;

    for (const auto& enemyPtr : worldMap_.enemies()) {
        if (enemyPtr == nullptr || !enemyPtr->isAlive()) {
            continue;
        }

        if (enemyPtr->isBoss()) {
            // Boss music only while the player is in the boss arena (the room
            // the boss was placed in), never from a neighbouring room.
            const RoomZone* bossZone = worldMap_.findZoneAt(enemyPtr->homePosition());
            if (playerZone != nullptr && bossZone != nullptr && playerZone == bossZone) {
                bossFight = true;
            }
        } else if (enemyPtr->isAttacking() || enemyPtr->state() == EnemyState::Chasing) {
            // A common enemy has spotted the player and is actively coming for
            // them (or is already biting).
            monsterThreat = true;
        }
    }

    if (monsterThreat) {
        monsterMusicTimer_ = kMonsterMusicHoldSeconds;
    }

    if (!playerAlive) {
        return;
    }

    if (bossFight) {
        audio_.playMusic("music_boss", 0.405f);
    } else if (monsterMusicTimer_ > 0.0f) {
        audio_.playMusic("music_monster", 0.47f);
    } else {
        audio_.playMusic("music_bg", 0.55f);
    }
}

void Game::updateMenuCamera(float dt) {
    menuCameraTime_ += dt;
    if (renderer_ == nullptr) {
        return;
    }

    int viewW = 1280;
    int viewH = 720;
    SDL_GetRenderOutputSize(renderer_, &viewW, &viewH);

    const float mapW = static_cast<float>(worldMap_.width()) * Room::kTileSize;
    const float mapH = static_cast<float>(worldMap_.height()) * Room::kTileSize;
    if (mapW <= 0.0f || mapH <= 0.0f) {
        return;
    }

    // Keep the view inside the map when it is larger than the window; otherwise
    // stay centred on it. The two slow sines give a continuous, unhurried flyover.
    const float halfW = static_cast<float>(viewW) * 0.5f;
    const float halfH = static_cast<float>(viewH) * 0.5f;
    const float minX = std::min(halfW, mapW * 0.5f);
    const float maxX = std::max(mapW - halfW, mapW * 0.5f);
    const float minY = std::min(halfH, mapH * 0.5f);
    const float maxY = std::max(mapH - halfH, mapH * 0.5f);

    const float t = menuCameraTime_;
    const float cameraX =
        (minX + maxX) * 0.5f + std::sin(t * 0.052f) * (maxX - minX) * 0.5f;
    const float cameraY = (minY + maxY) * 0.5f +
                          std::sin(t * 0.037f + 1.2f) * (maxY - minY) * 0.5f;
    renderer25d_.snapCamera(Vec2{cameraX, cameraY});
}

void Game::update(double deltaSeconds) {
    const float dt = static_cast<float>(deltaSeconds);

    audio_.update();
    ui_.updateVisuals(dt);
    updateMousePosition();

    if (ui_.mode() == UiMode::MainMenu) {
        updateMenuCamera(dt);
        return;
    }

    if (ui_.mode() == UiMode::HexAltar) {
        // Looping track while the player decides whether to take a pact; it
        // pauses the current music and resumes it on exit.
        audio_.playOverlayMusic("music_hex", 0.36f);
    }

    if (ui_.isBlockingGameplay()) {
        return;
    }

    updateVfx(dt);
    updateHexTransformation(dt);

    const bool* keyboardState = SDL_GetKeyboardState(nullptr);
    player_.handleInput(keyboardState);
    const Vec2 prevPlayerPos = player_.position();
    player_.update(dt, worldMap_);

    if (player_.isAlive() && (player_.position() - prevPlayerPos).lengthSquared() > 0.25f) {
        stepSoundTimer_ -= dt;
        if (stepSoundTimer_ <= 0.0f) {
            if (!player_.hexBonuses().silentSteps) {
                audio_.playSfx("step", 0.42f);
            }
            stepSoundTimer_ = 0.40f;
        }
    } else {
        stepSoundTimer_ = std::min(stepSoundTimer_, 0.08f);
    }

    updateGlassTraps(dt);
    dispatchGameplayEvents();

    worldMap_.updateVisitedZones(player_.position());
    updateEcholocation(dt);

    // Update nearby enemies on the continuous map
    const float healthBeforeEnemies = player_.senses().health;
    constexpr float kEnemyActiveRadiusSq = 1350.0f * 1350.0f;
    for (auto& enemyPtr : worldMap_.enemies()) {
        if (enemyPtr == nullptr) {
            continue;
        }
        if (!enemyPtr->isAlive()) {
            enemyPtr->updateDeathAnimation(dt);
            continue;
        }
        if ((enemyPtr->position() - player_.position()).lengthSquared() <=
            kEnemyActiveRadiusSq) {
            enemyPtr->update(dt, player_, worldMap_);
        }
    }
    if (player_.senses().health < healthBeforeEnemies - 0.01f) {
        audio_.playSfx("player_damage_taken", 0.64f);
    }

    if (playerAliveLastFrame_ && !player_.isAlive()) {
        audio_.playSfx("player_dead", 0.80f);
    }
    playerAliveLastFrame_ = player_.isAlive();

    updateMusic(dt);
    updateSixthSense(dt);
    updateWorldPrompt();

    renderer25d_.updateCamera(player_.position(), mouseRenderPos_, dt);
    player_.updateAim(renderer25d_.screenToWorld(mouseRenderPos_));
}

void Game::updateHexTransformation(float dt) {
    if (!transformationVfx_.active) {
        return;
    }

    const float step = std::max(0.0f, dt);
    transformationVfx_.elapsedSeconds += step;
    transformationVfx_.frameElapsedSeconds += step;

    if (transformationVfx_.afterglow) {
        transformationVfx_.afterglowProgress += step / kHexTransformationAfterglowDuration;
        if (transformationVfx_.afterglowProgress >= 1.0f) {
            finishHexTransformation();
        }
        return;
    }

    // Walk through the ritual frames using the per-frame duration table so the
    // build-up and the culmination can breathe at different speeds.
    while (transformationVfx_.frame < 4) {
        const float frameDuration =
            kHexTransformationFrameDurations[static_cast<std::size_t>(
                transformationVfx_.frame - 1)];
        if (transformationVfx_.frameElapsedSeconds < frameDuration) {
            return;
        }
        transformationVfx_.frameElapsedSeconds -= frameDuration;
        ++transformationVfx_.frame;
        if (transformationVfx_.frame == 4 && !transformationPactActivated_ &&
            !activateTransformationPact()) {
            finishHexTransformation();
            return;
        }
    }

    // The final frame holds for its full duration, then dissolves into the
    // afterglow instead of cutting straight back to gameplay.
    if (transformationVfx_.frameElapsedSeconds >=
        kHexTransformationFrameDurations[3]) {
        transformationVfx_.frameElapsedSeconds -=
            kHexTransformationFrameDurations[3];
        transformationVfx_.afterglow = true;
        transformationVfx_.afterglowProgress = 0.0f;
    }
}

bool Game::activateTransformationPact() {
    if (!hexSystem_.activateHex(transformationHexId_)) {
        std::fprintf(stderr,
                     "[Game] Could not activate pact '%s' during its transformation.\n",
                     transformationHexId_.c_str());
        if (transformationAltar_ != nullptr) {
            transformationAltar_->used = false;
        }
        transientPromptText_ = "[PAKT NIEDOSTEPNY]";
        transientPromptPos_ = player_.position();
        transientPromptTimer_ = 1.8f;
        return false;
    }

    player_.recalculateHexEffects(hexSystem_);
    std::vector<ItemInstance> overflow = player_.inventory().takeOverflowItems();
    for (std::size_t i = 0; i < overflow.size(); ++i) {
        const float ox =
            (i % 2 == 0 ? -1.0f : 1.0f) *
            (24.0f + 10.0f * static_cast<float>(i / 2));
        const float oy = 26.0f + 7.0f * static_cast<float>(i);
        worldMap_.spawnGroundItem(
            transformationAltarPosition_ + Vec2{ox, oy}, overflow[i]);
    }
    ui_.onHexActivated(player_);
    transformationPactActivated_ = true;
    renderer25d_.triggerCameraShake(5.5f, 0.55f);
    return true;
}

void Game::finishHexTransformation() {
    player_.setMovementLocked(false);
    transformationVfx_.active = false;
    transformationVfx_.frame = 1;
    transformationVfx_.elapsedSeconds = 0.0f;
    transformationVfx_.frameElapsedSeconds = 0.0f;
    transformationVfx_.afterglow = false;
    transformationVfx_.afterglowProgress = 0.0f;
    transformationHexId_.clear();
    transformationAltar_ = nullptr;
    transformationAltarPosition_ = Vec2{};
    transformationPactActivated_ = false;
}

void Game::render() {
    const bool mainMenu = ui_.mode() == UiMode::MainMenu;
    const SceneOverlayState overlay{
        &meleeSlashes_,
        &bulletTracers_,
        &noiseRings_,
        &sixthSensePulses_,
        &echolocationPulses_,
        (!ui_.isBlockingGameplay() && activeWorldPrompt_.has_value())
            ? &(*activeWorldPrompt_)
            : nullptr,
        ui_.isBlockingGameplay(),
        transformationVfx_.active ? &transformationVfx_ : nullptr,
        mainMenu,
    };

    renderer25d_.renderScene(
        worldMap_, player_, assets_, notebook_, mouseRenderPos_, overlay);

    if (ui_.isBlockingGameplay()) {
        ui_.render(renderer_, assets_, player_, worldMap_, hexSystem_, notebook_);
    } else {
        ui_.renderHud(renderer_, assets_, player_, worldMap_);
    }

    SDL_RenderPresent(renderer_);
}

} // namespace hackathon
