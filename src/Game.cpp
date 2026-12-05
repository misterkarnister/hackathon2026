#include "Game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace hackathon {

namespace {
constexpr float kDoorTransitionCooldown = 0.35f;
constexpr float kTransitionFadeSpeed = 3.2f;
constexpr float kItemPickupRadius = 52.0f;
constexpr float kNotePickupRadius = 52.0f;
constexpr float kInteractiveRadius = 68.0f;
constexpr float kMeleeCooldownSeconds = 0.42f;
constexpr float kPistolCooldownSeconds = 0.32f;
constexpr float kMeleeRustleRadius = 55.0f;
constexpr float kPistolNoiseRadius = 560.0f;
constexpr float kSixthSenseInterval = 1.55f;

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

    if (!renderer25d_.init(renderer_)) {
        shutdown();
        return false;
    }

    hexSystem_.loadCatalog(assets_.resolvePath("data/hexes.txt"));
    notebook_.loadCatalog(assets_.resolvePath("data/notes.txt"));

    if (!loadRooms()) {
        shutdown();
        return false;
    }

    timer_.start();
    running_ = true;
    return true;
}

bool Game::loadRooms() {
    struct RoomSource {
        const char* id;
        const char* relativePath;
    };

    constexpr std::array<RoomSource, 4> kRoomSources{{
        {"safe_room", "data/rooms/safe_room.txt"},
        {"room_01", "data/rooms/room_01.txt"},
        {"room_02", "data/rooms/room_02.txt"},
        {"room_03", "data/rooms/room_03.txt"},
    }};

    rooms_.clear();
    for (const auto& src : kRoomSources) {
        Room room;
        const auto fullPath = assets_.resolvePath(src.relativePath);
        if (!room.loadFromFile(src.id, fullPath)) {
            std::fprintf(stderr,
                         "[Game] Using generated fallback layout for room '%s'\n",
                         src.id);
            room.buildFallbackRoom(src.id);
        }
        rooms_.emplace(src.id, std::move(room));
    }

    currentRoomId_ = "room_01";
    Room* startRoom = currentRoomMutable();
    if (startRoom == nullptr) {
        return false;
    }

    startRoom->markVisited();
    player_.setPosition(startRoom->defaultSpawnWorld());
    player_.recalculateHexEffects(hexSystem_);
    renderer25d_.snapCamera(player_.position());
    transitionFadeAlpha_ = 0.75f;

    const std::string windowTitle = "Wszystko ma swoja cene | " + startRoom->name();
    SDL_SetWindowTitle(window_, windowTitle.c_str());
    return true;
}

void Game::restartRun() {
    player_.reset();
    hexSystem_.resetActiveHexes();
    notebook_.resetCollected();
    ui_.resetForNewRun();

    meleeSlashes_.clear();
    bulletTracers_.clear();
    noiseRings_.clear();
    sixthSensePulses_.clear();
    interactionPrompt_.clear();
    lastSelectedSlot_ = 0;

    loadRooms();
    showStatus("Rozpoczeto nowa probe");
}

bool Game::switchToRoom(const std::string& roomId, int spawnTileX, int spawnTileY) {
    const auto it = rooms_.find(roomId);
    if (it == rooms_.end()) {
        std::fprintf(stderr, "[Game] Target room '%s' does not exist\n", roomId.c_str());
        return false;
    }

    currentRoomId_ = roomId;
    Room& destination = it->second;
    destination.markVisited();

    const Vec2 spawnPos = destination.tileCenterWorld(spawnTileX, spawnTileY);
    player_.setPosition(spawnPos);
    renderer25d_.snapCamera(spawnPos);

    meleeSlashes_.clear();
    bulletTracers_.clear();
    noiseRings_.clear();
    sixthSensePulses_.clear();

    doorCooldownSeconds_ = kDoorTransitionCooldown;
    transitionFadeAlpha_ = 0.85f;

    const std::string windowTitle = "Wszystko ma swoja cene | " + destination.name();
    SDL_SetWindowTitle(window_, windowTitle.c_str());
    return true;
}

const Room* Game::currentRoom() const {
    const auto it = rooms_.find(currentRoomId_);
    return it == rooms_.end() ? nullptr : &it->second;
}

Room* Game::currentRoomMutable() {
    const auto it = rooms_.find(currentRoomId_);
    return it == rooms_.end() ? nullptr : &it->second;
}

void Game::showStatus(const std::string& message, float durationSeconds) {
    if (message.empty()) {
        return;
    }
    statusMessage_ = message;
    statusDuration_ = std::max(0.2f, durationSeconds);
    statusTimer_ = statusDuration_;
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
    rooms_.clear();
    meleeSlashes_.clear();
    bulletTracers_.clear();
    noiseRings_.clear();
    sixthSensePulses_.clear();
    renderer25d_.shutdown();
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

    // Route input to modal UI when TAB menu, Chest, or Hex Altar is open
    if (ui_.isBlockingGameplay()) {
        if (Room* room = currentRoomMutable(); room != nullptr) {
            std::string uiFeedback;
            ui_.handleEvent(
                event, renderer_, player_, *room, hexSystem_, notebook_, uiFeedback);
            if (!uiFeedback.empty()) {
                showStatus(uiFeedback);
            }
        }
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
                std::string feedback;
                player_.inventory().reloadPistol(feedback);
                showStatus(feedback);
            } else if (event.key.key == SDLK_G) {
                tryDropSelectedItem();
            } else if (event.key.key >= SDLK_1 && event.key.key <= SDLK_6) {
                const std::size_t idx =
                    static_cast<std::size_t>(event.key.key - SDLK_1);
                lastSelectedSlot_ = idx;
                std::string feedback;
                if (player_.inventory().equipOrUseSlot(idx, player_, feedback)) {
                    showStatus(feedback);
                } else if (!feedback.empty()) {
                    showStatus(feedback);
                }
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
    Room* room = currentRoomMutable();
    if (room == nullptr || !player_.isAlive()) {
        return;
    }

    // 1. Safe Room interactive objects (Chest & Hex Altar)
    if (const InteractiveObject* prop =
            room->findNearestInteractive(player_.position(), kInteractiveRadius);
        prop != nullptr) {
        if (prop->kind == InteractiveKind::Chest) {
            ui_.openChestStorage();
        } else {
            ui_.openHexAltar();
        }
        return;
    }

    // 2. Collectible Notebook pages
    if (const auto noteIdx =
            room->findNearestGroundNote(player_.position(), kNotePickupRadius);
        noteIdx.has_value()) {
        const std::string noteId = room->takeGroundNote(*noteIdx);
        notebook_.collectNote(noteId);
        if (const NoteEntry* entry = notebook_.findNote(noteId); entry != nullptr) {
            showStatus("Zebrano notatke: " + entry->title + " ([TAB] Notatnik)", 3.5f);
        } else {
            showStatus("Zebrano strone do Notatnika ([TAB])", 3.5f);
        }
        return;
    }

    // 3. Regular items
    tryPickupNearestItem();
}

void Game::tryPickupNearestItem() {
    Room* room = currentRoomMutable();
    if (room == nullptr || !player_.isAlive()) {
        return;
    }

    const auto nearestIdx =
        room->findNearestGroundItem(player_.position(), kItemPickupRadius);
    if (!nearestIdx.has_value()) {
        return;
    }

    ItemInstance& candidate =
        const_cast<ItemInstance&>(room->groundItems()[*nearestIdx].item);
    const std::string pickedName = candidate.name;

    if (player_.inventory().transferIn(candidate)) {
        (void)room->takeGroundItem(*nearestIdx);
        if (const auto eq = player_.inventory().equippedSlot(); eq.has_value()) {
            lastSelectedSlot_ = *eq;
        }
        showStatus("Podniesiono: " + pickedName);
    } else {
        showStatus("Ekwipunek pelny [6/6]! Skorzystaj ze Skrzyni lub [G] wyrzuc");
    }
}

void Game::tryDropSelectedItem() {
    Room* room = currentRoomMutable();
    if (room == nullptr || !player_.isAlive()) {
        return;
    }

    const std::size_t targetSlot =
        player_.inventory().equippedSlot().value_or(lastSelectedSlot_);
    const auto dropped = player_.inventory().dropSlot(targetSlot);
    if (!dropped.has_value()) {
        showStatus("Wybrany slot jest pusty");
        return;
    }

    showStatus("Wyrzucono: " + dropped->name);
    room->spawnGroundItem(player_.position(), *dropped);
}

void Game::performPrimaryAttack() {
    Room* room = currentRoomMutable();
    if (room == nullptr || !player_.canAttack()) {
        return;
    }

    const ItemInstance* weapon = player_.inventory().equippedItem();
    if (weapon == nullptr) {
        showStatus("Brak wyposazonej broni! Wybierz slot [1-6] lub [TAB]");
        return;
    }

    const ItemInstance weaponCopy = *weapon;
    if (weaponCopy.type == ItemType::MeleeWeapon) {
        performMeleeAttack(weaponCopy, *room);
    } else if (weaponCopy.type == ItemType::Pistol) {
        performPistolAttack(weaponCopy, *room);
    }
}

void Game::performMeleeAttack(const ItemInstance& weapon, Room& room) {
    player_.startAttackCooldown(kMeleeCooldownSeconds);

    const Vec2 attackOrigin{player_.position().x, player_.position().y - 18.0f};
    const Vec2 aimDir = player_.aimDirection();

    meleeSlashes_.push_back(MeleeSlashVfx{
        attackOrigin,
        player_.aimAngleRadians(),
        weapon.range,
        0.16f,
        0.16f,
    });

    room.emitNoise(player_.position(), kMeleeRustleRadius);

    constexpr float kCosHalfArc = 0.52f;
    bool hitAnyEnemy = false;
    int killsCount = 0;

    const float effectiveDamage =
        weapon.damage * player_.hexBonuses().meleeDamageMultiplier;

    for (auto& enemyPtr : room.enemies()) {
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
        if (!room.hasLineOfSight(playerCheck, enemyCheck)) {
            continue;
        }

        enemyPtr->takeDamage(effectiveDamage, aimDir * 240.0f, room);
        hitAnyEnemy = true;
        if (!enemyPtr->isAlive()) {
            ++killsCount;
        }
    }

    if (killsCount > 0 && player_.hexBonuses().healOnKill > 0.0f) {
        player_.heal(player_.hexBonuses().healOnKill * static_cast<float>(killsCount));
    }

    if (hitAnyEnemy && player_.shouldConsumeMeleeDurability()) {
        bool broken = false;
        player_.inventory().damageEquippedMelee(broken);
        if (broken) {
            showStatus("Bron biala pekla po uderzeniu!");
        }
    }
}

void Game::performPistolAttack(const ItemInstance& weapon, Room& room) {
    if (!player_.inventory().consumeEquippedPistolAmmo()) {
        showStatus("Pusty magazynek! Wcisnij [R] aby przeladowac");
        return;
    }

    player_.startAttackCooldown(kPistolCooldownSeconds);

    const Vec2 shotOrigin = player_.flashlightOriginWorld();
    const Vec2 aimDir = player_.aimDirection();
    const float wallDist = room.raycastWallDistance(shotOrigin, aimDir, weapon.range);

    float closestHitDist = wallDist;
    Enemy* hitEnemy = nullptr;
    constexpr float kEnemyHitRadius = 21.0f;

    for (auto& enemyPtr : room.enemies()) {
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
        hitEnemy->takeDamage(effectiveDmg, aimDir * 310.0f, room);
        if (!hitEnemy->isAlive() && player_.hexBonuses().healOnKill > 0.0f) {
            player_.heal(player_.hexBonuses().healOnKill);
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
    room.emitNoise(player_.position(), effectiveNoise);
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

    if (statusTimer_ > 0.0f) {
        statusTimer_ = std::max(0.0f, statusTimer_ - dt);
    }
}

void Game::updateSixthSense(float dt, const Room& room) {
    if (!player_.isAlive() || room.isSafeRoom()) {
        return;
    }

    sixthSenseTimer_ -= dt;
    if (sixthSenseTimer_ > 0.0f) {
        return;
    }
    sixthSenseTimer_ = kSixthSenseInterval;

    const float maxRange = player_.senses().sixthSenseRange;
    const float maxRangeSq = maxRange * maxRange;
    const Vec2 playerEye{player_.position().x, player_.position().y - 16.0f};

    for (const auto& enemyPtr : room.enemies()) {
        if (enemyPtr == nullptr || !enemyPtr->isAlive()) {
            continue;
        }
        const float distSq = (enemyPtr->position() - player_.position()).lengthSquared();
        if (distSq > maxRangeSq) {
            continue;
        }

        const Vec2 enemyEye{enemyPtr->position().x, enemyPtr->position().y - 16.0f};
        // Sixth Sense specifically reveals hidden threats behind walls!
        if (!room.hasLineOfSight(playerEye, enemyEye)) {
            sixthSensePulses_.push_back(SixthSensePulseVfx{
                enemyPtr->position(),
                44.0f,
                1.15f,
                1.15f,
            });
        }
    }

    // Debuff: phantom hallucination pulses behind walls when Sixth Sense is cursed
    if (player_.senses().sixthSenseHallucinations && room.width() > 2 &&
        room.height() > 2) {
        for (int attempt = 0; attempt < 8; ++attempt) {
            const int rx = 1 + static_cast<int>(nextRandom(rngState_) %
                                                static_cast<std::uint32_t>(room.width() - 2));
            const int ry = 1 + static_cast<int>(nextRandom(rngState_) %
                                                static_cast<std::uint32_t>(room.height() - 2));
            if (room.tileAt(rx, ry) != TileType::Floor) {
                continue;
            }
            const Vec2 fakePos = room.tileCenterWorld(rx, ry);
            const float dSq = (fakePos - player_.position()).lengthSquared();
            if (dSq > 95.0f * 95.0f && dSq <= maxRangeSq &&
                !room.hasLineOfSight(playerEye, fakePos)) {
                sixthSensePulses_.push_back(SixthSensePulseVfx{
                    fakePos,
                    44.0f,
                    1.15f,
                    1.15f,
                });
                break;
            }
        }
    }
}

void Game::update(double deltaSeconds) {
    const float dt = static_cast<float>(deltaSeconds);

    ui_.updateVisuals(dt);
    updateMousePosition();

    // Pause world simulation when TAB menu, Chest, or Hex Altar is open
    if (ui_.isBlockingGameplay()) {
        if (statusTimer_ > 0.0f) {
            statusTimer_ = std::max(0.0f, statusTimer_ - dt);
        }
        return;
    }

    if (doorCooldownSeconds_ > 0.0f) {
        doorCooldownSeconds_ = std::max(0.0f, doorCooldownSeconds_ - dt);
    }
    if (transitionFadeAlpha_ > 0.0f) {
        transitionFadeAlpha_ =
            std::max(0.0f, transitionFadeAlpha_ - kTransitionFadeSpeed * dt);
    }

    updateVfx(dt);
    interactionPrompt_.clear();

    Room* room = currentRoomMutable();
    if (room == nullptr) {
        return;
    }

    const bool* keyboardState = SDL_GetKeyboardState(nullptr);
    player_.handleInput(keyboardState);
    player_.update(dt, *room);

    for (auto& enemyPtr : room->enemies()) {
        if (enemyPtr != nullptr && enemyPtr->isAlive()) {
            enemyPtr->update(dt, player_, *room);
        }
    }

    updateSixthSense(dt, *room);

    if (player_.isAlive()) {
        if (const InteractiveObject* prop =
                room->findNearestInteractive(player_.position(), kInteractiveRadius);
            prop != nullptr) {
            interactionPrompt_ = prop->kind == InteractiveKind::Chest
                                     ? "[E] Otworz Skrzynie Depozytowa"
                                     : "[E] Zbadaj Oltarz Hexow";
        } else if (const auto noteIdx =
                       room->findNearestGroundNote(player_.position(), kNotePickupRadius);
                   noteIdx.has_value()) {
            const std::string& nid = room->groundNotes()[*noteIdx].noteId;
            const NoteEntry* entry = notebook_.findNote(nid);
            interactionPrompt_ =
                "[E] Przeczytaj notatke: " +
                (entry != nullptr ? entry->title : std::string("Strona dziennika"));
        } else if (const auto itemIdx =
                       room->findNearestGroundItem(player_.position(), kItemPickupRadius);
                   itemIdx.has_value()) {
            interactionPrompt_ =
                "[E] Podnies: " + room->groundItems()[*itemIdx].item.name;
        }

        if (doorCooldownSeconds_ <= 0.0f) {
            if (DoorLink* door = room->findTriggeredDoorMutable(player_.collider());
                door != nullptr) {
                if (!door->unlocked) {
                    if (player_.inventory().hasKey(door->requiredKeyId)) {
                        door->unlocked = true;
                        showStatus("Otwarto zamkniete drzwi kluczem!");
                    } else {
                        interactionPrompt_ =
                            "[Drzwi zamkniete - wymagany klucz: " + door->requiredKeyId + "]";
                    }
                }

                if (door->unlocked) {
                    const std::string targetId = door->targetRoomId;
                    const int targetX = door->targetTileX;
                    const int targetY = door->targetTileY;
                    switchToRoom(targetId, targetX, targetY);
                    room = currentRoomMutable();
                    if (room == nullptr) {
                        return;
                    }
                }
            }
        }
    }

    renderer25d_.updateCamera(player_.position(), mouseRenderPos_, dt);
    player_.updateAim(renderer25d_.screenToWorld(mouseRenderPos_));
}

void Game::render() {
    const Room* room = currentRoom();
    if (room == nullptr) {
        return;
    }

    const float statusAlpha =
        statusTimer_ > 0.0f ? std::min(1.0f, statusTimer_ / 0.5f) : 0.0f;

    const SceneOverlayState overlay{
        &meleeSlashes_,
        &bulletTracers_,
        &noiseRings_,
        &sixthSensePulses_,
        ui_.isBlockingGameplay() ? std::string{} : interactionPrompt_,
        statusMessage_,
        statusAlpha,
        transitionFadeAlpha_,
        ui_.isBlockingGameplay(),
    };

    renderer25d_.renderScene(*room, player_, assets_, mouseRenderPos_, overlay);

    if (ui_.isBlockingGameplay()) {
        ui_.render(renderer_,
                   assets_,
                   player_,
                   rooms_,
                   currentRoomId_,
                   hexSystem_,
                   notebook_);
    }

    SDL_RenderPresent(renderer_);
}

} // namespace hackathon
