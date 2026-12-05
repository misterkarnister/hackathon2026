#pragma once

#include "Enemy.hpp"
#include "Item.hpp"
#include "Types.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hackathon {

enum class TileType : std::uint8_t {
    Empty = 0,
    Floor,
    Wall,
    Door,
};

enum class RoomMapStatus : std::uint8_t {
    Undiscovered = 0,
    Visited, // Red: items, notes, puzzles, or enemies remain in zone
    Cleared, // Blue: zone completely cleared
};

struct RoomZone {
    std::string id;
    std::string name;
    int tileX = 0;
    int tileY = 0;
    int tileW = 0;
    int tileH = 0;
    bool isSafeRoom = false;
    bool visited = false;

    [[nodiscard]] AABB worldBounds(float tileSize = 64.0f) const {
        return AABB{
            static_cast<float>(tileX) * tileSize,
            static_cast<float>(tileY) * tileSize,
            static_cast<float>(tileW) * tileSize,
            static_cast<float>(tileH) * tileSize,
        };
    }
};

enum class DoorLockType : std::uint8_t {
    None = 0,
    Key,
    CodePuzzle,
};

struct WorldDoor {
    int tileX = 0;
    int tileY = 0;
    bool open = true;
    DoorLockType lockType = DoorLockType::None;
    std::string requiredKeyId;
    std::string doorTag;
    std::string lockHint;
};

enum class InteractiveKind : std::uint8_t {
    Chest = 0,
    HexAltar,
    Keypad,
    AlarmTerminal,
    ExitDoor,
};

struct InteractiveObject {
    InteractiveKind kind = InteractiveKind::Chest;
    int tileX = 0;
    int tileY = 0;
    Vec2 position{};
    AABB solidBox{};
    bool hasSolidCollision = true;

    // Single-Hex Altar fields
    std::string linkedHexId;
    bool used = false;

    // Keypad puzzle fields
    std::string passCode;
    std::string targetDoorTag;
    std::string puzzleTitle;
    bool solved = false;

    // Alarm terminal lure target
    Vec2 lureTargetWorld{};
};

struct RayHit {
    float distance = 0.0f;      // World distance along the ray to the hit (or maxDistance)
    bool hitSolid = false;      // True if a wall / closed door tile stopped the ray
    bool hitHorizontalFace = false; // True if the ray crossed a Y boundary (north/south face)
    int tileX = 0;              // Tile that stopped the ray
    int tileY = 0;
};

struct GroundNote {
    Vec2 position{};
    std::string noteId;
};

enum class PosterStyle : std::uint8_t {
    Paper = 0, // Printed sheet pinned to the wall (default)
    Scratch,   // Dry plaster scratched with a code/word
    Blood,     // Digits or letters smeared in dried blood
};

// A lore document pinned to a visible wall face. Only south-facing wall faces
// (wall tile with a floor tile directly below) are supported by the 2.5D
// renderer, so faceDy is always +1 for spawned posters.
struct WallPoster {
    std::string id;
    int tileX = 0;
    int tileY = 0;
    Vec2 position{}; // Interaction anchor on the wall/floor boundary
    int faceDx = 0;
    int faceDy = 1;
    PosterStyle style = PosterStyle::Paper;
};

enum class DecalKind : std::uint8_t {
    BloodPool = 0,
    BloodDrag,
    OverturnedStroller,
    CreepyTeddy,
    ScatteredPapers,
    BrokenGlass,
    WallBlood,
};

struct MapDecal {
    DecalKind kind = DecalKind::BloodPool;
    int tileX = 0;
    int tileY = 0;
    Vec2 position{};
    float angleDegrees = 0.0f;
    float scale = 1.0f;
    std::uint32_t variant = 0;
};

class Room {
public:
    static constexpr float kTileSize = 64.0f;
    static constexpr float kWallHeight = 48.0f;

    Room() = default;
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;
    Room(Room&&) noexcept = default;
    Room& operator=(Room&&) noexcept = default;

    bool loadFromFile(const std::string& mapId, const std::filesystem::path& filePath);
    void buildFallbackRoom(const std::string& mapId);

    [[nodiscard]] const std::string& id() const { return id_; }
    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }

    [[nodiscard]] TileType tileAt(int tx, int ty) const;
    [[nodiscard]] bool isWallTile(int tx, int ty) const;
    [[nodiscard]] bool isBlockingTile(int tx, int ty) const;

    [[nodiscard]] Vec2 tileCenterWorld(int tx, int ty) const;
    [[nodiscard]] Vec2 defaultSpawnWorld() const;

    // Zone management for continuous world + TAB Map
    const RoomZone* updateVisitedZones(Vec2 playerWorldPos);
    [[nodiscard]] const RoomZone* findZoneAt(Vec2 worldPos) const;
    [[nodiscard]] bool isSafeZoneAt(Vec2 worldPos) const;
    [[nodiscard]] const std::vector<RoomZone>& zones() const { return zones_; }
    [[nodiscard]] RoomMapStatus zoneStatus(const RoomZone& zone) const;

    // Collision & visibility raycasts
    [[nodiscard]] bool collidesWithWalls(const AABB& box, bool blockSafeZones = false) const;
    [[nodiscard]] bool hasLineOfSight(Vec2 fromWorld, Vec2 toWorld) const;
    [[nodiscard]] float raycastWallDistance(Vec2 origin,
                                            Vec2 directionNormalized,
                                            float maxDistance) const;
    // Exact grid traversal (DDA) used by the light occlusion system
    [[nodiscard]] RayHit castRayDDA(Vec2 origin,
                                    Vec2 directionNormalized,
                                    float maxDistance) const;

    // Physical doors on continuous map
    [[nodiscard]] const std::vector<WorldDoor>& doors() const { return doors_; }
    [[nodiscard]] const WorldDoor* findDoorAtTile(int tx, int ty) const;
    [[nodiscard]] WorldDoor* findNearestClosedDoor(Vec2 worldPos, float maxRadius);
    [[nodiscard]] const WorldDoor* findNearestClosedDoor(Vec2 worldPos, float maxRadius) const;
    int unlockDoorsByTag(const std::string& doorTag);

    // Items & Notes
    [[nodiscard]] const std::vector<GroundItem>& groundItems() const {
        return groundItems_;
    }
    [[nodiscard]] const std::vector<MapDecal>& decals() const { return decals_; }
    [[nodiscard]] std::optional<std::size_t> findNearestGroundItem(
        Vec2 worldPos,
        float maxPickupRadius) const;
    ItemInstance takeGroundItem(std::size_t index);
    void spawnGroundItem(Vec2 worldPos, ItemInstance item);

    [[nodiscard]] const std::vector<GroundNote>& groundNotes() const {
        return groundNotes_;
    }
    [[nodiscard]] std::optional<std::size_t> findNearestGroundNote(
        Vec2 worldPos,
        float maxPickupRadius) const;
    std::string takeGroundNote(std::size_t index);

    // Wall posters (lore documents bound to visible wall faces)
    [[nodiscard]] const std::vector<WallPoster>& posters() const { return posters_; }
    [[nodiscard]] const WallPoster* findNearestPoster(Vec2 worldPos,
                                                      float maxInteractRadius) const;

    // Interactive props (Chest, Single-Hex Altar, Keypad)
    [[nodiscard]] const std::vector<InteractiveObject>& interactiveObjects() const {
        return interactiveObjects_;
    }
    [[nodiscard]] InteractiveObject* findNearestInteractiveMutable(
        Vec2 worldPos,
        float maxInteractRadius);
    [[nodiscard]] const InteractiveObject* findNearestInteractive(
        Vec2 worldPos,
        float maxInteractRadius) const;

    // Enemies
    [[nodiscard]] const std::vector<std::unique_ptr<Enemy>>& enemies() const {
        return enemies_;
    }
    [[nodiscard]] std::vector<std::unique_ptr<Enemy>>& enemies() { return enemies_; }

    // Spawns up to `count` enemies of `kind` on free floor tiles inside a zone.
    // Returns the number actually spawned.
    int spawnEnemiesInZone(const std::string& zoneId,
                           const std::string& kind,
                           int count,
                           Vec2 avoidWorld,
                           float minAvoidDistance = 220.0f);

    // When commonOnly is true, bosses ignore the noise (used by glass traps).
    void emitNoise(Vec2 origin, float radius, bool commonOnly = false);

    [[nodiscard]] bool alarmTriggered() const { return alarmTriggered_; }
    void triggerAlarm(Vec2 lureWorldPos);

private:
    std::string id_;
    std::string name_ = "Kompleks Badawczy";
    int width_ = 0;
    int height_ = 0;
    int spawnTileX_ = 2;
    int spawnTileY_ = 2;
    bool alarmTriggered_ = false;

    std::vector<TileType> tiles_;
    std::vector<RoomZone> zones_;
    std::vector<WorldDoor> doors_;
    std::vector<GroundItem> groundItems_;
    std::vector<GroundNote> groundNotes_;
    std::vector<WallPoster> posters_;
    std::vector<MapDecal> decals_;
    std::vector<InteractiveObject> interactiveObjects_;
    std::vector<std::unique_ptr<Enemy>> enemies_;
};

} // namespace hackathon
