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
    Visited, // Red: items, notes, locked doors, or enemies remain
    Cleared, // Blue: completely cleared
};

enum class InteractiveKind : std::uint8_t {
    Chest = 0,
    HexAltar,
};

struct InteractiveObject {
    InteractiveKind kind = InteractiveKind::Chest;
    int tileX = 0;
    int tileY = 0;
    Vec2 position{};
    AABB solidBox{};
};

struct GroundNote {
    Vec2 position{};
    std::string noteId;
};

struct DoorLink {
    int tileX = 0;
    int tileY = 0;
    std::string targetRoomId;
    int targetTileX = 1;
    int targetTileY = 1;
    std::string requiredKeyId;
    bool unlocked = true;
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

    bool loadFromFile(const std::string& roomId, const std::filesystem::path& filePath);
    void buildFallbackRoom(const std::string& roomId);

    [[nodiscard]] const std::string& id() const { return id_; }
    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    [[nodiscard]] ColorRGBA ambientColor() const { return ambientColor_; }

    [[nodiscard]] bool isSafeRoom() const { return isSafeRoom_; }
    [[nodiscard]] int mapGridX() const { return mapGridX_; }
    [[nodiscard]] int mapGridY() const { return mapGridY_; }
    void markVisited() { visited_ = true; }
    [[nodiscard]] bool visited() const { return visited_; }
    [[nodiscard]] bool isCleared() const;
    [[nodiscard]] RoomMapStatus mapStatus() const;

    [[nodiscard]] TileType tileAt(int tx, int ty) const;
    [[nodiscard]] bool isSolidTile(int tx, int ty) const;

    [[nodiscard]] Vec2 tileCenterWorld(int tx, int ty) const;
    [[nodiscard]] Vec2 defaultSpawnWorld() const;

    [[nodiscard]] bool collidesWithWalls(const AABB& box) const;
    [[nodiscard]] bool hasLineOfSight(Vec2 fromWorld, Vec2 toWorld) const;
    [[nodiscard]] float raycastWallDistance(Vec2 origin,
                                            Vec2 directionNormalized,
                                            float maxDistance) const;

    [[nodiscard]] DoorLink* findTriggeredDoorMutable(const AABB& box);
    [[nodiscard]] const DoorLink* findTriggeredDoor(const AABB& box) const;
    [[nodiscard]] const std::vector<DoorLink>& doors() const { return doors_; }

    [[nodiscard]] const std::vector<GroundItem>& groundItems() const {
        return groundItems_;
    }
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

    [[nodiscard]] const std::vector<InteractiveObject>& interactiveObjects() const {
        return interactiveObjects_;
    }
    [[nodiscard]] const InteractiveObject* findNearestInteractive(
        Vec2 worldPos,
        float maxInteractRadius) const;

    [[nodiscard]] const std::vector<std::unique_ptr<Enemy>>& enemies() const {
        return enemies_;
    }
    [[nodiscard]] std::vector<std::unique_ptr<Enemy>>& enemies() { return enemies_; }

    void emitNoise(Vec2 origin, float radius);

private:
    std::string id_;
    std::string name_ = "Unnamed Room";
    int width_ = 0;
    int height_ = 0;
    int spawnTileX_ = 2;
    int spawnTileY_ = 2;
    int mapGridX_ = 0;
    int mapGridY_ = 0;
    bool isSafeRoom_ = false;
    bool visited_ = false;
    ColorRGBA ambientColor_{12, 15, 24, 255};
    std::vector<TileType> tiles_;
    std::vector<DoorLink> doors_;
    std::vector<GroundItem> groundItems_;
    std::vector<GroundNote> groundNotes_;
    std::vector<InteractiveObject> interactiveObjects_;
    std::vector<std::unique_ptr<Enemy>> enemies_;
};

} // namespace hackathon
