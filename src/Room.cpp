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

struct PendingInteractiveSpawn {
    InteractiveKind kind = InteractiveKind::Chest;
    int tileX = 0;
    int tileY = 0;
};

struct PendingEnemySpawn {
    int tileX = 0;
    int tileY = 0;
    std::string kind;
};

} // namespace

bool Room::loadFromFile(const std::string& roomId, const std::filesystem::path& filePath) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        const std::u8string u8 = filePath.u8string();
        const std::string pathStr(reinterpret_cast<const char*>(u8.c_str()), u8.size());
        std::fprintf(stderr, "[Room] Failed to open room file '%s'\n", pathStr.c_str());
        return false;
    }

    id_ = roomId;
    name_ = roomId;
    ambientColor_ = ColorRGBA{12, 15, 24, 255};
    isSafeRoom_ = false;
    visited_ = false;
    mapGridX_ = 0;
    mapGridY_ = 0;
    doors_.clear();
    tiles_.clear();
    groundItems_.clear();
    groundNotes_.clear();
    interactiveObjects_.clear();
    enemies_.clear();
    width_ = 0;
    height_ = 0;
    spawnTileX_ = 2;
    spawnTileY_ = 2;

    std::vector<std::string> rawRows;
    std::vector<PendingItemSpawn> pendingItems;
    std::vector<PendingNoteSpawn> pendingNotes;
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
        } else if (keyword == "safe_room") {
            std::string val;
            if (iss >> val) {
                isSafeRoom_ = (val == "1" || val == "true" || val == "yes");
            }
        } else if (keyword == "map_pos") {
            iss >> mapGridX_ >> mapGridY_;
        } else if (keyword == "ambient") {
            int r = 12;
            int g = 15;
            int b = 24;
            if (iss >> r >> g >> b) {
                ambientColor_.r = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
                ambientColor_.g = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
                ambientColor_.b = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
                ambientColor_.a = 255;
            }
        } else if (keyword == "door") {
            DoorLink link;
            if (iss >> link.tileX >> link.tileY >> link.targetRoomId >> link.targetTileX >>
                link.targetTileY) {
                link.unlocked = true;
                doors_.push_back(std::move(link));
            }
        } else if (keyword == "door_locked") {
            DoorLink link;
            if (iss >> link.tileX >> link.tileY >> link.targetRoomId >> link.targetTileX >>
                link.targetTileY >> link.requiredKeyId) {
                link.unlocked = link.requiredKeyId.empty();
                doors_.push_back(std::move(link));
            }
        } else if (keyword == "chest") {
            int tx = 0;
            int ty = 0;
            if (iss >> tx >> ty) {
                pendingInteractives.push_back(
                    PendingInteractiveSpawn{InteractiveKind::Chest, tx, ty});
            }
        } else if (keyword == "hex_altar") {
            int tx = 0;
            int ty = 0;
            if (iss >> tx >> ty) {
                pendingInteractives.push_back(
                    PendingInteractiveSpawn{InteractiveKind::HexAltar, tx, ty});
            }
        } else if (keyword == "note") {
            int tx = 0;
            int ty = 0;
            std::string noteId;
            if (iss >> tx >> ty >> noteId) {
                pendingNotes.push_back(PendingNoteSpawn{tx, ty, std::move(noteId)});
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
                    int dur = 10;
                    if (!(iss >> dur)) {
                        dur = 10;
                    }
                    spawn.item = makeMeleePipe(dur);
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
        }
    }

    height_ = static_cast<int>(rawRows.size());
    if (width_ <= 0 || height_ <= 0) {
        std::fprintf(stderr, "[Room] Room '%s' has empty layout\n", roomId.c_str());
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

    for (const auto& door : doors_) {
        if (door.tileX >= 0 && door.tileX < width_ && door.tileY >= 0 && door.tileY < height_) {
            tiles_[static_cast<std::size_t>(door.tileY * width_ + door.tileX)] = TileType::Door;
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

    for (const auto& pending : pendingInteractives) {
        const Vec2 center = tileCenterWorld(pending.tileX, pending.tileY);
        const float boxW = pending.kind == InteractiveKind::Chest ? 46.0f : 44.0f;
        const float boxH = 30.0f;
        interactiveObjects_.push_back(InteractiveObject{
            pending.kind,
            pending.tileX,
            pending.tileY,
            center,
            AABB{center.x - boxW * 0.5f, center.y - boxH * 0.5f, boxW, boxH},
        });
    }

    // Safe Room enforces zero enemies even if someone accidentally adds one in txt
    if (!isSafeRoom_) {
        for (const auto& pending : pendingEnemies) {
            const Vec2 spawnPos = tileCenterWorld(pending.tileX, pending.tileY);
            if (pending.kind == "common") {
                enemies_.push_back(std::make_unique<CommonEnemy>(spawnPos));
            }
        }
    }

    return true;
}

void Room::buildFallbackRoom(const std::string& roomId) {
    id_ = roomId;
    name_ = "Fallback Room";
    width_ = 12;
    height_ = 9;
    spawnTileX_ = 2;
    spawnTileY_ = 4;
    ambientColor_ = ColorRGBA{14, 16, 24, 255};
    isSafeRoom_ = false;
    visited_ = false;
    doors_.clear();
    groundItems_.clear();
    groundNotes_.clear();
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
}

bool Room::isCleared() const {
    if (!groundItems_.empty() || !groundNotes_.empty()) {
        return false;
    }

    for (const auto& door : doors_) {
        if (!door.unlocked) {
            return false;
        }
    }

    for (const auto& enemy : enemies_) {
        if (enemy != nullptr && enemy->isAlive()) {
            return false;
        }
    }

    return true;
}

RoomMapStatus Room::mapStatus() const {
    if (!visited_) {
        return RoomMapStatus::Undiscovered;
    }
    return isCleared() ? RoomMapStatus::Cleared : RoomMapStatus::Visited;
}

TileType Room::tileAt(int tx, int ty) const {
    if (tx < 0 || ty < 0 || tx >= width_ || ty >= height_) {
        return TileType::Wall;
    }
    return tiles_[static_cast<std::size_t>(ty * width_ + tx)];
}

bool Room::isSolidTile(int tx, int ty) const {
    const TileType type = tileAt(tx, ty);
    return type == TileType::Wall || type == TileType::Empty;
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

bool Room::collidesWithWalls(const AABB& box) const {
    const int minTx = static_cast<int>(std::floor(box.x / kTileSize));
    const int maxTx = static_cast<int>(std::floor((box.x + box.w - 0.001f) / kTileSize));
    const int minTy = static_cast<int>(std::floor(box.y / kTileSize));
    const int maxTy = static_cast<int>(std::floor((box.y + box.h - 0.001f) / kTileSize));

    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (!isSolidTile(tx, ty)) {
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
        if (box.intersects(obj.solidBox)) {
            return true;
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
    constexpr float kStepSize = 12.0f;
    for (float d = kStepSize; d < totalDist; d += kStepSize) {
        const Vec2 sample = fromWorld + stepDir * d;
        const int tx = static_cast<int>(std::floor(sample.x / kTileSize));
        const int ty = static_cast<int>(std::floor(sample.y / kTileSize));
        if (isSolidTile(tx, ty)) {
            return false;
        }
    }
    return true;
}

float Room::raycastWallDistance(Vec2 origin,
                                Vec2 directionNormalized,
                                float maxDistance) const {
    constexpr float kStepSize = 6.0f;
    for (float d = kStepSize; d <= maxDistance; d += kStepSize) {
        const Vec2 sample = origin + directionNormalized * d;
        const int tx = static_cast<int>(std::floor(sample.x / kTileSize));
        const int ty = static_cast<int>(std::floor(sample.y / kTileSize));
        if (isSolidTile(tx, ty)) {
            return d;
        }
    }
    return maxDistance;
}

DoorLink* Room::findTriggeredDoorMutable(const AABB& box) {
    constexpr float kTriggerInset = 10.0f;
    for (auto& door : doors_) {
        const AABB doorTrigger{
            static_cast<float>(door.tileX) * kTileSize + kTriggerInset,
            static_cast<float>(door.tileY) * kTileSize + kTriggerInset,
            kTileSize - 2.0f * kTriggerInset,
            kTileSize - 2.0f * kTriggerInset,
        };
        if (box.intersects(doorTrigger)) {
            return &door;
        }
    }
    return nullptr;
}

const DoorLink* Room::findTriggeredDoor(const AABB& box) const {
    constexpr float kTriggerInset = 10.0f;
    for (const auto& door : doors_) {
        const AABB doorTrigger{
            static_cast<float>(door.tileX) * kTileSize + kTriggerInset,
            static_cast<float>(door.tileY) * kTileSize + kTriggerInset,
            kTileSize - 2.0f * kTriggerInset,
            kTileSize - 2.0f * kTriggerInset,
        };
        if (box.intersects(doorTrigger)) {
            return &door;
        }
    }
    return nullptr;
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

const InteractiveObject* Room::findNearestInteractive(Vec2 worldPos,
                                                      float maxInteractRadius) const {
    const float maxSq = maxInteractRadius * maxInteractRadius;
    float bestSq = maxSq;
    const InteractiveObject* bestObj = nullptr;

    for (const auto& obj : interactiveObjects_) {
        const float dSq = (obj.position - worldPos).lengthSquared();
        if (dSq <= bestSq) {
            bestSq = dSq;
            bestObj = &obj;
        }
    }
    return bestObj;
}

void Room::emitNoise(Vec2 origin, float radius) {
    for (auto& enemy : enemies_) {
        if (enemy != nullptr && enemy->isAlive()) {
            enemy->alertToNoise(origin, radius);
        }
    }
}

} // namespace hackathon
