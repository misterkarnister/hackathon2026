#include "Room.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <utility>

namespace hackathon {

namespace {

std::string trim(const std::string& input) {
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = input.find_last_not_of(" \t\r\n");
    return input.substr(first, last - first + 1);
}

std::string stripCarriageReturn(std::string line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return line;
}

struct PendingItemSpawn {
    int tileX = 0;
    int tileY = 0;
    ItemInstance item{};
};

struct PendingNoteSpawn {
    int tileX = 0;
    int tileY = 0;
    std::string noteId;
};

struct PendingPosterSpawn {
    int tileX = 0;
    int tileY = 0;
    std::string posterId;
    PosterStyle style = PosterStyle::Paper;
};

struct PendingInteractiveSpawn {
    InteractiveKind kind = InteractiveKind::Chest;
    int tileX = 0;
    int tileY = 0;
    std::string paramA;
    std::string paramB;
    std::string title;
    int lureTileX = 0;
    int lureTileY = 0;
};

struct PendingEnemySpawn {
    int tileX = 0;
    int tileY = 0;
    std::string kind;
};

struct PendingDecalSpawn {
    DecalKind kind = DecalKind::BloodPool;
    int tileX = 0;
    int tileY = 0;
    float angleDegrees = 0.0f;
    float scale = 1.0f;
};

std::optional<DecalKind> parseDecalKind(const std::string& token) {
    if (token == "blood_pool") {
        return DecalKind::BloodPool;
    }
    if (token == "blood_drag") {
        return DecalKind::BloodDrag;
    }
    if (token == "stroller") {
        return DecalKind::OverturnedStroller;
    }
    if (token == "teddy") {
        return DecalKind::CreepyTeddy;
    }
    if (token == "papers") {
        return DecalKind::ScatteredPapers;
    }
    if (token == "glass") {
        return DecalKind::BrokenGlass;
    }
    if (token == "wall_blood") {
        return DecalKind::WallBlood;
    }
    return std::nullopt;
}

} // namespace

bool Room::loadFromFile(const std::string& mapId, const std::filesystem::path& filePath) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        const std::u8string u8 = filePath.u8string();
        const std::string pathStr(reinterpret_cast<const char*>(u8.c_str()), u8.size());
        std::fprintf(stderr, "[Room] Failed to open world map '%s'\n", pathStr.c_str());
        return false;
    }

    id_ = mapId;
    name_ = "Kompleks Azylu";
    tiles_.clear();
    zones_.clear();
    doors_.clear();
    groundItems_.clear();
    groundNotes_.clear();
    posters_.clear();
    decals_.clear();
    interactiveObjects_.clear();
    enemies_.clear();
    width_ = 0;
    height_ = 0;
    spawnTileX_ = 2;
    spawnTileY_ = 2;
    alarmTriggered_ = false;

    std::vector<std::string> rawRows;
    std::vector<WorldDoor> configuredDoors;
    std::vector<PendingItemSpawn> pendingItems;
    std::vector<PendingNoteSpawn> pendingNotes;
    std::vector<PendingPosterSpawn> pendingPosters;
    std::vector<PendingDecalSpawn> pendingDecals;
    std::vector<PendingInteractiveSpawn> pendingInteractives;
    std::vector<PendingEnemySpawn> pendingEnemies;
    bool inLayout = false;
    bool spawnFound = false;

    std::string rawLine;
    while (std::getline(file, rawLine)) {
        rawLine = stripCarriageReturn(std::move(rawLine));

        if (inLayout) {
            const std::string trimmed = trim(rawLine);
            if (trimmed == "layout_end") {
                inLayout = false;
                continue;
            }
            rawRows.push_back(rawLine);
            width_ = std::max(width_, static_cast<int>(rawLine.size()));
            continue;
        }

        const std::string line = trim(rawLine);
        if (line.empty() || line[0] == '#') {
            continue;
        }

        if (line == "layout_begin") {
            inLayout = true;
            continue;
        }

        std::istringstream iss(line);
        std::string keyword;
        iss >> keyword;

        if (keyword == "name") {
            std::string rest;
            std::getline(iss, rest);
            name_ = trim(rest);
        } else if (keyword == "zone") {
            RoomZone z;
            int safeInt = 0;
            if (iss >> z.id >> z.tileX >> z.tileY >> z.tileW >> z.tileH >> safeInt) {
                z.isSafeRoom = (safeInt != 0);
                std::string restName;
                std::getline(iss, restName);
                z.name = trim(restName);
                if (z.name.empty()) {
                    z.name = z.id;
                }
                zones_.push_back(std::move(z));
            }
        } else if (keyword == "door_key") {
            WorldDoor d;
            if (iss >> d.tileX >> d.tileY >> d.requiredKeyId) {
                d.open = false;
                d.lockType = DoorLockType::Key;
                std::string rest;
                std::getline(iss, rest);
                d.lockHint = trim(rest);
                configuredDoors.push_back(std::move(d));
            }
        } else if (keyword == "door_code") {
            WorldDoor d;
            if (iss >> d.tileX >> d.tileY >> d.doorTag) {
                d.open = false;
                d.lockType = DoorLockType::CodePuzzle;
                std::string rest;
                std::getline(iss, rest);
                d.lockHint = trim(rest);
                configuredDoors.push_back(std::move(d));
            }
        } else if (keyword == "chest") {
            int tx = 0;
            int ty = 0;
            if (iss >> tx >> ty) {
                pendingInteractives.push_back(
                    PendingInteractiveSpawn{InteractiveKind::Chest, tx, ty, {}, {}, {}});
            }
        } else if (keyword == "hex_altar") {
            int tx = 0;
            int ty = 0;
            std::string hexId;
            if (iss >> tx >> ty >> hexId) {
                pendingInteractives.push_back(PendingInteractiveSpawn{
                    InteractiveKind::HexAltar, tx, ty, std::move(hexId), {}, {}});
            }
        } else if (keyword == "keypad") {
            int tx = 0;
            int ty = 0;
            std::string code;
            std::string doorTag;
            if (iss >> tx >> ty >> code >> doorTag) {
                std::string restTitle;
                std::getline(iss, restTitle);
                restTitle = trim(restTitle);
                if (restTitle.empty()) {
                    restTitle = "Zamek Szyfrowy";
                }
                pendingInteractives.push_back(PendingInteractiveSpawn{
                    InteractiveKind::Keypad,
                    tx,
                    ty,
                    std::move(code),
                    std::move(doorTag),
                    std::move(restTitle),
                    0,
                    0,
                });
            }
        } else if (keyword == "alarm_terminal") {
            int tx = 0;
            int ty = 0;
            int lureX = 0;
            int lureY = 0;
            if (iss >> tx >> ty >> lureX >> lureY) {
                pendingInteractives.push_back(PendingInteractiveSpawn{
                    InteractiveKind::AlarmTerminal,
                    tx,
                    ty,
                    {},
                    {},
                    {},
                    lureX,
                    lureY,
                });
            }
        } else if (keyword == "exit_door") {
            int tx = 0;
            int ty = 0;
            if (iss >> tx >> ty) {
                pendingInteractives.push_back(PendingInteractiveSpawn{
                    InteractiveKind::ExitDoor,
                    tx,
                    ty,
                    {},
                    {},
                    {},
                    0,
                    0,
                });
            }
        } else if (keyword == "note") {
            int tx = 0;
            int ty = 0;
            std::string noteId;
            if (iss >> tx >> ty >> noteId) {
                pendingNotes.push_back(PendingNoteSpawn{tx, ty, std::move(noteId)});
            }
        } else if (keyword == "poster") {
            int tx = 0;
            int ty = 0;
            std::string posterId;
            if (iss >> tx >> ty >> posterId) {
                PendingPosterSpawn spawn;
                spawn.tileX = tx;
                spawn.tileY = ty;
                spawn.posterId = std::move(posterId);
                spawn.style = PosterStyle::Paper;

                std::string styleToken;
                if (iss >> styleToken) {
                    if (styleToken == "scratch") {
                        spawn.style = PosterStyle::Scratch;
                    } else if (styleToken == "blood") {
                        spawn.style = PosterStyle::Blood;
                    } else if (styleToken != "paper") {
                        std::fprintf(stderr,
                                     "[Room] Unknown poster style '%s' at (%d,%d) - "
                                     "using paper\n",
                                     styleToken.c_str(),
                                     tx,
                                     ty);
                    }
                }
                pendingPosters.push_back(std::move(spawn));
            }
        } else if (keyword == "item") {
            int tx = 0;
            int ty = 0;
            std::string itemKind;
            if (iss >> tx >> ty >> itemKind) {
                PendingItemSpawn spawn;
                spawn.tileX = tx;
                spawn.tileY = ty;

                if (itemKind == "melee_pipe") {
                    int dur = 12;
                    if (!(iss >> dur)) {
                        dur = 12;
                    }
                    // Legacy map alias: this old object name is now a knife.
                    spawn.item = makeKnife(dur);
                    pendingItems.push_back(std::move(spawn));
                } else if (itemKind == "knife") {
                    int dur = 12;
                    if (!(iss >> dur)) {
                        dur = 12;
                    }
                    spawn.item = makeKnife(dur);
                    pendingItems.push_back(std::move(spawn));
                } else if (itemKind == "pistol") {
                    int ammo = 6;
                    if (!(iss >> ammo)) {
                        ammo = 6;
                    }
                    spawn.item = makePistol(ammo);
                    pendingItems.push_back(std::move(spawn));
                } else if (itemKind == "ammo") {
                    int rounds = 8;
                    if (!(iss >> rounds)) {
                        rounds = 8;
                    }
                    spawn.item = makePistolAmmo(rounds);
                    pendingItems.push_back(std::move(spawn));
                } else if (itemKind == "medkit") {
                    spawn.item = makeMedkit();
                    pendingItems.push_back(std::move(spawn));
                } else if (itemKind == "key") {
                    std::string keyId;
                    if (iss >> keyId) {
                        std::string restName;
                        std::getline(iss, restName);
                        restName = trim(restName);
                        if (restName.empty()) {
                            restName = "Klucz: " + keyId;
                        }
                        spawn.item = makeKey(keyId, restName);
                        pendingItems.push_back(std::move(spawn));
                    }
                }
            }
        } else if (keyword == "enemy") {
            PendingEnemySpawn enemySpawn;
            if (iss >> enemySpawn.tileX >> enemySpawn.tileY >> enemySpawn.kind) {
                pendingEnemies.push_back(std::move(enemySpawn));
            }
        } else if (keyword == "decal") {
            int tx = 0;
            int ty = 0;
            std::string kindName;
            if (iss >> tx >> ty >> kindName) {
                if (const auto kindOpt = parseDecalKind(kindName); kindOpt.has_value()) {
                    PendingDecalSpawn decalSpawn;
                    decalSpawn.kind = *kindOpt;
                    decalSpawn.tileX = tx;
                    decalSpawn.tileY = ty;
                    if (!(iss >> decalSpawn.angleDegrees)) {
                        decalSpawn.angleDegrees = 0.0f;
                    }
                    if (!(iss >> decalSpawn.scale)) {
                        decalSpawn.scale = 1.0f;
                    }
                    decalSpawn.scale = std::clamp(decalSpawn.scale, 0.5f, 2.0f);
                    pendingDecals.push_back(decalSpawn);
                }
            }
        }
    }

    height_ = static_cast<int>(rawRows.size());
    if (width_ <= 0 || height_ <= 0) {
        std::fprintf(stderr, "[Room] Map '%s' has empty layout\n", mapId.c_str());
        return false;
    }

    tiles_.assign(static_cast<std::size_t>(width_ * height_), TileType::Empty);

    for (int y = 0; y < height_; ++y) {
        const std::string& row = rawRows[static_cast<std::size_t>(y)];
        for (int x = 0; x < static_cast<int>(row.size()); ++x) {
            const char ch = row[static_cast<std::size_t>(x)];
            TileType type = TileType::Empty;
            switch (ch) {
                case '#':
                    type = TileType::Wall;
                    break;
                case '.':
                    type = TileType::Floor;
                    break;
                case 'D':
                    type = TileType::Door;
                    doors_.push_back(WorldDoor{x, y, true, DoorLockType::None, {}, {}, {}});
                    break;
                case 'S':
                    type = TileType::Floor;
                    spawnTileX_ = x;
                    spawnTileY_ = y;
                    spawnFound = true;
                    break;
                default:
                    type = TileType::Empty;
                    break;
            }
            tiles_[static_cast<std::size_t>(y * width_ + x)] = type;
        }
    }

    // Apply locked door overrides onto 'D' tiles (or create Door tiles if specified)
    for (const auto& cfg : configuredDoors) {
        if (cfg.tileX < 0 || cfg.tileX >= width_ || cfg.tileY < 0 || cfg.tileY >= height_) {
            continue;
        }
        tiles_[static_cast<std::size_t>(cfg.tileY * width_ + cfg.tileX)] = TileType::Door;
        bool matched = false;
        for (auto& existing : doors_) {
            if (existing.tileX == cfg.tileX && existing.tileY == cfg.tileY) {
                existing = cfg;
                matched = true;
                break;
            }
        }
        if (!matched) {
            doors_.push_back(cfg);
        }
    }

    if (!spawnFound) {
        for (int y = 0; y < height_ && !spawnFound; ++y) {
            for (int x = 0; x < width_; ++x) {
                if (tileAt(x, y) == TileType::Floor) {
                    spawnTileX_ = x;
                    spawnTileY_ = y;
                    spawnFound = true;
                    break;
                }
            }
        }
    }

    for (auto& pending : pendingItems) {
        groundItems_.push_back(GroundItem{
            tileCenterWorld(pending.tileX, pending.tileY),
            std::move(pending.item),
        });
    }

    for (auto& pending : pendingNotes) {
        groundNotes_.push_back(GroundNote{
            tileCenterWorld(pending.tileX, pending.tileY),
            std::move(pending.noteId),
        });
    }

    for (const auto& pending : pendingPosters) {
        if (tileAt(pending.tileX, pending.tileY) != TileType::Wall) {
            std::fprintf(stderr,
                         "[Room] Poster '%s' at (%d,%d) is not on a wall tile - skipped\n",
                         pending.posterId.c_str(),
                         pending.tileX,
                         pending.tileY);
            continue;
        }
        if (tileAt(pending.tileX, pending.tileY + 1) != TileType::Floor) {
            std::fprintf(stderr,
                         "[Room] Poster '%s' at (%d,%d) has no visible south face - "
                         "skipped\n",
                         pending.posterId.c_str(),
                         pending.tileX,
                         pending.tileY);
            continue;
        }

        WallPoster poster;
        poster.id = pending.posterId;
        poster.tileX = pending.tileX;
        poster.tileY = pending.tileY;
        poster.position = tileCenterWorld(pending.tileX, pending.tileY) +
                          Vec2{0.0f, kTileSize * 0.5f};
        poster.faceDx = 0;
        poster.faceDy = 1;
        poster.style = pending.style;
        posters_.push_back(std::move(poster));
    }

    for (const auto& pending : pendingDecals) {
        decals_.push_back(MapDecal{
            pending.kind,
            pending.tileX,
            pending.tileY,
            tileCenterWorld(pending.tileX, pending.tileY),
            pending.angleDegrees,
            pending.scale,
            static_cast<std::uint32_t>(pending.tileX * 37 + pending.tileY * 17),
        });
    }

    for (auto& pending : pendingInteractives) {
        const Vec2 center = tileCenterWorld(pending.tileX, pending.tileY);
        InteractiveObject obj;
        obj.kind = pending.kind;
        obj.tileX = pending.tileX;
        obj.tileY = pending.tileY;
        obj.position = center;

        if (pending.kind == InteractiveKind::Chest) {
            obj.solidBox = AABB{center.x - 23.0f, center.y - 15.0f, 46.0f, 30.0f};
            obj.hasSolidCollision = true;
        } else if (pending.kind == InteractiveKind::HexAltar) {
            obj.solidBox = AABB{center.x - 22.0f, center.y - 15.0f, 44.0f, 30.0f};
            obj.hasSolidCollision = true;
            obj.linkedHexId = std::move(pending.paramA);
            obj.used = false;
        } else if (pending.kind == InteractiveKind::Keypad) {
            obj.solidBox = AABB{center.x - 14.0f, center.y - 12.0f, 28.0f, 24.0f};
            obj.hasSolidCollision = false; // Floor/pedestal terminal easy to approach
            obj.passCode = std::move(pending.paramA);
            obj.targetDoorTag = std::move(pending.paramB);
            obj.puzzleTitle = std::move(pending.title);
            obj.solved = false;
        } else if (pending.kind == InteractiveKind::AlarmTerminal) {
            obj.solidBox = AABB{center.x - 16.0f, center.y - 12.0f, 32.0f, 24.0f};
            obj.hasSolidCollision = false;
            obj.used = false;
            obj.lureTargetWorld = tileCenterWorld(pending.lureTileX, pending.lureTileY);
        } else if (pending.kind == InteractiveKind::ExitDoor) {
            obj.solidBox = AABB{center.x - 28.0f, center.y - 20.0f, 56.0f, 40.0f};
            obj.hasSolidCollision = false;
        }

        interactiveObjects_.push_back(std::move(obj));
    }

    for (const auto& pending : pendingEnemies) {
        const Vec2 spawnPos = tileCenterWorld(pending.tileX, pending.tileY);
        if (isSafeZoneAt(spawnPos)) {
            continue;
        }
        if (pending.kind == "common") {
            enemies_.push_back(std::make_unique<CommonEnemy>(spawnPos));
        } else if (pending.kind == "boss") {
            enemies_.push_back(std::make_unique<BossEnemy>(spawnPos));
        }
    }

    return true;
}

void Room::buildFallbackRoom(const std::string& mapId) {
    id_ = mapId;
    name_ = "Fallback Sector";
    width_ = 16;
    height_ = 12;
    spawnTileX_ = 3;
    spawnTileY_ = 5;
    alarmTriggered_ = false;
    zones_.clear();
    doors_.clear();
    groundItems_.clear();
    groundNotes_.clear();
    posters_.clear();
    decals_.clear();
    interactiveObjects_.clear();
    enemies_.clear();
    tiles_.assign(static_cast<std::size_t>(width_ * height_), TileType::Floor);

    for (int x = 0; x < width_; ++x) {
        tiles_[static_cast<std::size_t>(x)] = TileType::Wall;
        tiles_[static_cast<std::size_t>((height_ - 1) * width_ + x)] = TileType::Wall;
    }
    for (int y = 0; y < height_; ++y) {
        tiles_[static_cast<std::size_t>(y * width_)] = TileType::Wall;
        tiles_[static_cast<std::size_t>(y * width_ + (width_ - 1))] = TileType::Wall;
    }
    zones_.push_back(RoomZone{"fallback", "Sektor Awaryjny", 0, 0, width_, height_, true, true});
}

TileType Room::tileAt(int tx, int ty) const {
    if (tx < 0 || ty < 0 || tx >= width_ || ty >= height_) {
        return TileType::Wall;
    }
    return tiles_[static_cast<std::size_t>(ty * width_ + tx)];
}

bool Room::isWallTile(int tx, int ty) const {
    const TileType t = tileAt(tx, ty);
    return t == TileType::Wall || t == TileType::Empty;
}

bool Room::isBlockingTile(int tx, int ty) const {
    const TileType t = tileAt(tx, ty);
    if (t == TileType::Wall || t == TileType::Empty) {
        return true;
    }
    if (t == TileType::Door) {
        if (const WorldDoor* d = findDoorAtTile(tx, ty); d != nullptr && !d->open) {
            return true;
        }
    }
    return false;
}

Vec2 Room::tileCenterWorld(int tx, int ty) const {
    return Vec2{
        (static_cast<float>(tx) + 0.5f) * kTileSize,
        (static_cast<float>(ty) + 0.5f) * kTileSize,
    };
}

Vec2 Room::defaultSpawnWorld() const {
    return tileCenterWorld(spawnTileX_, spawnTileY_);
}

const RoomZone* Room::updateVisitedZones(Vec2 playerWorldPos) {
    const RoomZone* active = nullptr;
    for (auto& zone : zones_) {
        if (zone.worldBounds(kTileSize).containsPoint(playerWorldPos)) {
            zone.visited = true;
            active = &zone;
        }
    }
    return active;
}

const RoomZone* Room::findZoneAt(Vec2 worldPos) const {
    for (const auto& zone : zones_) {
        if (zone.worldBounds(kTileSize).containsPoint(worldPos)) {
            return &zone;
        }
    }
    return nullptr;
}

bool Room::isSafeZoneAt(Vec2 worldPos) const {
    for (const auto& zone : zones_) {
        if (zone.isSafeRoom && zone.worldBounds(kTileSize).containsPoint(worldPos)) {
            return true;
        }
    }
    return false;
}

RoomMapStatus Room::zoneStatus(const RoomZone& zone) const {
    if (!zone.visited) {
        return RoomMapStatus::Undiscovered;
    }

    const AABB bounds = zone.worldBounds(kTileSize);

    for (const auto& item : groundItems_) {
        if (bounds.containsPoint(item.position)) {
            return RoomMapStatus::Visited;
        }
    }

    for (const auto& note : groundNotes_) {
        if (bounds.containsPoint(note.position)) {
            return RoomMapStatus::Visited;
        }
    }

    for (const auto& obj : interactiveObjects_) {
        if (!bounds.containsPoint(obj.position)) {
            continue;
        }
        if (obj.kind == InteractiveKind::Keypad && !obj.solved) {
            return RoomMapStatus::Visited;
        }
    }

    for (const auto& enemy : enemies_) {
        if (enemy != nullptr && enemy->isAlive() &&
            bounds.containsPoint(enemy->position())) {
            return RoomMapStatus::Visited;
        }
    }

    return RoomMapStatus::Cleared;
}

bool Room::collidesWithWalls(const AABB& box, bool blockSafeZones) const {
    const int minTx = static_cast<int>(std::floor(box.x / kTileSize));
    const int maxTx = static_cast<int>(std::floor((box.x + box.w - 0.001f) / kTileSize));
    const int minTy = static_cast<int>(std::floor(box.y / kTileSize));
    const int maxTy = static_cast<int>(std::floor((box.y + box.h - 0.001f) / kTileSize));

    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (!isBlockingTile(tx, ty)) {
                continue;
            }
            const AABB tileBox{
                static_cast<float>(tx) * kTileSize,
                static_cast<float>(ty) * kTileSize,
                kTileSize,
                kTileSize,
            };
            if (box.intersects(tileBox)) {
                return true;
            }
        }
    }

    for (const auto& obj : interactiveObjects_) {
        if (obj.hasSolidCollision && box.intersects(obj.solidBox)) {
            return true;
        }
    }

    if (blockSafeZones) {
        for (const auto& zone : zones_) {
            if (zone.isSafeRoom && box.intersects(zone.worldBounds(kTileSize))) {
                return true;
            }
        }
    }

    return false;
}

bool Room::hasLineOfSight(Vec2 fromWorld, Vec2 toWorld) const {
    const Vec2 delta = toWorld - fromWorld;
    const float totalDist = delta.length();
    if (totalDist <= 1.0f) {
        return true;
    }

    const Vec2 stepDir = delta * (1.0f / totalDist);
    constexpr float kStepSize = 10.0f;
    for (float d = kStepSize; d < totalDist; d += kStepSize) {
        const Vec2 sample = fromWorld + stepDir * d;
        const int tx = static_cast<int>(std::floor(sample.x / kTileSize));
        const int ty = static_cast<int>(std::floor(sample.y / kTileSize));
        if (isBlockingTile(tx, ty)) {
            return false;
        }
    }
    return true;
}

float Room::raycastWallDistance(Vec2 origin,
                                Vec2 directionNormalized,
                                float maxDistance) const {
    constexpr float kStepSize = 5.0f;
    for (float d = kStepSize; d <= maxDistance; d += kStepSize) {
        const Vec2 sample = origin + directionNormalized * d;
        const int tx = static_cast<int>(std::floor(sample.x / kTileSize));
        const int ty = static_cast<int>(std::floor(sample.y / kTileSize));
        if (isBlockingTile(tx, ty)) {
            return d;
        }
    }
    return maxDistance;
}

RayHit Room::castRayDDA(Vec2 origin, Vec2 dir, float maxDistance) const {
    RayHit result{};
    result.distance = maxDistance;

    int mapX = static_cast<int>(std::floor(origin.x / kTileSize));
    int mapY = static_cast<int>(std::floor(origin.y / kTileSize));

    constexpr float kHuge = 1.0e30f;
    const float absDx = std::abs(dir.x);
    const float absDy = std::abs(dir.y);
    const float deltaX = absDx > 1.0e-6f ? kTileSize / absDx : kHuge;
    const float deltaY = absDy > 1.0e-6f ? kTileSize / absDy : kHuge;

    int stepX = 0;
    int stepY = 0;
    float sideX = kHuge;
    float sideY = kHuge;

    if (absDx > 1.0e-6f) {
        if (dir.x < 0.0f) {
            stepX = -1;
            sideX = (origin.x - static_cast<float>(mapX) * kTileSize) / absDx;
        } else {
            stepX = 1;
            sideX = (static_cast<float>(mapX + 1) * kTileSize - origin.x) / absDx;
        }
    }
    if (absDy > 1.0e-6f) {
        if (dir.y < 0.0f) {
            stepY = -1;
            sideY = (origin.y - static_cast<float>(mapY) * kTileSize) / absDy;
        } else {
            stepY = 1;
            sideY = (static_cast<float>(mapY + 1) * kTileSize - origin.y) / absDy;
        }
    }

    // Traverse tile boundaries one by one until a blocking tile or max range
    for (int guard = 0; guard < 1024; ++guard) {
        float dist = 0.0f;
        bool horizontalFace = false;
        if (sideX < sideY) {
            dist = sideX;
            sideX += deltaX;
            mapX += stepX;
            horizontalFace = false;
        } else {
            dist = sideY;
            sideY += deltaY;
            mapY += stepY;
            horizontalFace = true;
        }

        if (dist >= maxDistance) {
            return result;
        }

        if (isBlockingTile(mapX, mapY)) {
            result.distance = dist;
            result.hitSolid = true;
            result.hitHorizontalFace = horizontalFace;
            result.tileX = mapX;
            result.tileY = mapY;
            return result;
        }
    }

    return result;
}

const WorldDoor* Room::findDoorAtTile(int tx, int ty) const {
    for (const auto& door : doors_) {
        if (door.tileX == tx && door.tileY == ty) {
            return &door;
        }
    }
    return nullptr;
}

WorldDoor* Room::findNearestClosedDoor(Vec2 worldPos, float maxRadius) {
    const float maxSq = maxRadius * maxRadius;
    float bestSq = maxSq;
    WorldDoor* best = nullptr;

    for (auto& door : doors_) {
        if (door.open) {
            continue;
        }
        const Vec2 center = tileCenterWorld(door.tileX, door.tileY);
        const float dSq = (center - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            best = &door;
        }
    }
    return best;
}

const WorldDoor* Room::findNearestClosedDoor(Vec2 worldPos, float maxRadius) const {
    const float maxSq = maxRadius * maxRadius;
    float bestSq = maxSq;
    const WorldDoor* best = nullptr;

    for (const auto& door : doors_) {
        if (door.open) {
            continue;
        }
        const Vec2 center = tileCenterWorld(door.tileX, door.tileY);
        const float dSq = (center - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            best = &door;
        }
    }
    return best;
}

int Room::unlockDoorsByTag(const std::string& doorTag) {
    if (doorTag.empty()) {
        return 0;
    }
    int count = 0;
    for (auto& door : doors_) {
        if (!door.open && door.doorTag == doorTag) {
            door.open = true;
            ++count;
        }
    }
    return count;
}

std::optional<std::size_t> Room::findNearestGroundItem(Vec2 worldPos,
                                                       float maxPickupRadius) const {
    const float maxSq = maxPickupRadius * maxPickupRadius;
    float bestSq = maxSq;
    std::optional<std::size_t> bestIdx;

    for (std::size_t i = 0; i < groundItems_.size(); ++i) {
        const float dSq = (groundItems_[i].position - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            bestIdx = i;
        }
    }
    return bestIdx;
}

ItemInstance Room::takeGroundItem(std::size_t index) {
    ItemInstance taken = std::move(groundItems_[index].item);
    groundItems_.erase(groundItems_.begin() + static_cast<std::ptrdiff_t>(index));
    return taken;
}

void Room::spawnGroundItem(Vec2 worldPos, ItemInstance item) {
    groundItems_.push_back(GroundItem{worldPos, std::move(item)});
}

std::optional<std::size_t> Room::findNearestGroundNote(Vec2 worldPos,
                                                       float maxPickupRadius) const {
    const float maxSq = maxPickupRadius * maxPickupRadius;
    float bestSq = maxSq;
    std::optional<std::size_t> bestIdx;

    for (std::size_t i = 0; i < groundNotes_.size(); ++i) {
        const float dSq = (groundNotes_[i].position - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            bestIdx = i;
        }
    }
    return bestIdx;
}

std::string Room::takeGroundNote(std::size_t index) {
    std::string id = std::move(groundNotes_[index].noteId);
    groundNotes_.erase(groundNotes_.begin() + static_cast<std::ptrdiff_t>(index));
    return id;
}

const WallPoster* Room::findNearestPoster(Vec2 worldPos,
                                          float maxInteractRadius) const {
    const float maxSq = maxInteractRadius * maxInteractRadius;
    float bestSq = maxSq;
    const WallPoster* bestPoster = nullptr;

    for (const auto& poster : posters_) {
        // The visible face points south; require the player to stand on the
        // floor below the wall so the poster cannot be read through the wall.
        if (worldPos.y < poster.position.y - 4.0f) {
            continue;
        }
        const float dSq = (poster.position - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            bestPoster = &poster;
        }
    }
    return bestPoster;
}

InteractiveObject* Room::findNearestInteractiveMutable(Vec2 worldPos,
                                                       float maxInteractRadius) {
    const float maxSq = maxInteractRadius * maxInteractRadius;
    float bestSq = maxSq;
    InteractiveObject* bestObj = nullptr;

    for (auto& obj : interactiveObjects_) {
        if ((obj.kind == InteractiveKind::HexAltar ||
             obj.kind == InteractiveKind::AlarmTerminal) &&
            obj.used) {
            continue;
        }
        const float dSq = (obj.position - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            bestObj = &obj;
        }
    }
    return bestObj;
}

const InteractiveObject* Room::findNearestInteractive(Vec2 worldPos,
                                                      float maxInteractRadius) const {
    const float maxSq = maxInteractRadius * maxInteractRadius;
    float bestSq = maxSq;
    const InteractiveObject* bestObj = nullptr;

    for (const auto& obj : interactiveObjects_) {
        if (obj.kind == InteractiveKind::HexAltar && obj.used) {
            continue;
        }
        const float dSq = (obj.position - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            bestObj = &obj;
        }
    }
    return bestObj;
}

void Room::emitNoise(Vec2 origin, float radius, bool commonOnly) {
    for (auto& enemy : enemies_) {
        if (enemy == nullptr || !enemy->isAlive()) {
            continue;
        }
        if (commonOnly && enemy->isBoss()) {
            continue;
        }
        enemy->alertToNoise(origin, radius);
    }
}

int Room::spawnEnemiesInZone(const std::string& zoneId,
                             const std::string& kind,
                             int count,
                             Vec2 avoidWorld,
                             float minAvoidDistance) {
    if (count <= 0 || (kind != "common" && kind != "boss")) {
        return 0;
    }

    const RoomZone* zone = nullptr;
    for (const auto& candidate : zones_) {
        if (candidate.id == zoneId) {
            zone = &candidate;
            break;
        }
    }
    if (zone == nullptr) {
        return 0;
    }

    const float avoidSq = minAvoidDistance * minAvoidDistance;
    std::vector<Vec2> candidates;
    for (int ty = zone->tileY; ty < zone->tileY + zone->tileH; ++ty) {
        for (int tx = zone->tileX; tx < zone->tileX + zone->tileW; ++tx) {
            if (tileAt(tx, ty) != TileType::Floor) {
                continue;
            }
            const Vec2 pos = tileCenterWorld(tx, ty);
            if (isSafeZoneAt(pos)) {
                continue;
            }
            if ((pos - avoidWorld).lengthSquared() < avoidSq) {
                continue;
            }

            bool nearExistingEnemy = false;
            for (const auto& enemy : enemies_) {
                if (enemy != nullptr && enemy->isAlive() &&
                    (enemy->position() - pos).lengthSquared() < 90.0f * 90.0f) {
                    nearExistingEnemy = true;
                    break;
                }
            }
            if (nearExistingEnemy) {
                continue;
            }
            candidates.push_back(pos);
        }
    }

    if (candidates.empty()) {
        return 0;
    }

    std::vector<Vec2> chosen;
    int spawned = 0;
    auto trySpawn = [&](const Vec2& pos) {
        if (spawned >= count) {
            return;
        }
        if ((pos - avoidWorld).lengthSquared() < avoidSq) {
            return;
        }
        for (const Vec2& existing : chosen) {
            if ((existing - pos).lengthSquared() < 96.0f * 96.0f) {
                return;
            }
        }

        chosen.push_back(pos);
        std::unique_ptr<Enemy> enemy;
        if (kind == "boss") {
            enemy = std::make_unique<BossEnemy>(pos);
        } else {
            enemy = std::make_unique<CommonEnemy>(pos);
        }
        // Newly spawned ambushers immediately investigate the disturbance.
        enemy->alertToNoise(avoidWorld, 4000.0f);
        enemies_.push_back(std::move(enemy));
        ++spawned;
    };

    const int total = static_cast<int>(candidates.size());
    const int step = std::max(1, total / std::max(1, count));
    for (int i = 0; i < total && spawned < count; i += step) {
        trySpawn(candidates[static_cast<std::size_t>(i)]);
    }
    for (int i = 0; i < total && spawned < count; ++i) {
        trySpawn(candidates[static_cast<std::size_t>(i)]);
    }

    return spawned;
}

void Room::triggerAlarm(Vec2 lureWorldPos) {
    if (alarmTriggered_) {
        return;
    }
    alarmTriggered_ = true;
    for (auto& enemy : enemies_) {
        if (enemy != nullptr && enemy->isAlive()) {
            enemy->onAlarmTriggered(lureWorldPos);
        }
    }
}

} // namespace hackathon
