#pragma once

#include "Item.hpp"
#include "Types.hpp"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_render.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

namespace hackathon {

class AssetManager;
class HexSystem;
class Notebook;
class Player;
class Room;

enum class UiMode : std::uint8_t {
    None = 0,
    PauseMenu,
    ChestStorage,
    HexAltar,
};

enum class MenuTab : std::uint8_t {
    Inventory = 0,
    Map = 1,
    Notebook = 2,
};

class UiSystem {
public:
    static constexpr std::size_t kChestCapacity = 12;

    UiSystem() = default;

    void resetForNewRun();
    void updateVisuals(float deltaSeconds);

    [[nodiscard]] UiMode mode() const { return mode_; }
    [[nodiscard]] bool isBlockingGameplay() const { return mode_ != UiMode::None; }

    void togglePauseMenu();
    void openPauseMenuOnTab(MenuTab tab);
    void openChestStorage();
    void openHexAltar();
    void closeAll();

    void handleEvent(const SDL_Event& event,
                     SDL_Renderer* renderer,
                     Player& player,
                     Room& currentRoom,
                     HexSystem& hexSystem,
                     const Notebook& notebook,
                     std::string& outFeedback);

    void render(SDL_Renderer* renderer,
                const AssetManager& assets,
                const Player& player,
                const std::unordered_map<std::string, Room>& rooms,
                const std::string& currentRoomId,
                const HexSystem& hexSystem,
                const Notebook& notebook);

private:
    bool transferItemToChest(ItemInstance& inOutItem);
    void cycleTab(int direction);

    void handlePauseMenuClick(Vec2 mousePos,
                              int viewW,
                              int viewH,
                              Player& player,
                              Room& currentRoom,
                              const Notebook& notebook,
                              std::string& outFeedback);
    void handleChestClick(Vec2 mousePos,
                          int viewW,
                          int viewH,
                          Player& player,
                          std::string& outFeedback);
    void handleHexAltarClick(Vec2 mousePos,
                             int viewW,
                             int viewH,
                             Player& player,
                             HexSystem& hexSystem,
                             std::string& outFeedback);

    void renderPauseMenu(SDL_Renderer* renderer,
                         int viewW,
                         int viewH,
                         const AssetManager& assets,
                         const Player& player,
                         const std::unordered_map<std::string, Room>& rooms,
                         const std::string& currentRoomId,
                         const HexSystem& hexSystem,
                         const Notebook& notebook);
    void renderInventoryTab(SDL_Renderer* renderer,
                            const SDL_FRect& contentRect,
                            const AssetManager& assets,
                            const Player& player,
                            const HexSystem& hexSystem);
    void renderEkgMonitor(SDL_Renderer* renderer,
                          const SDL_FRect& box,
                          const Player& player);
    void renderMapTab(SDL_Renderer* renderer,
                      const SDL_FRect& contentRect,
                      const Player& player,
                      const std::unordered_map<std::string, Room>& rooms,
                      const std::string& currentRoomId);
    void renderNotebookTab(SDL_Renderer* renderer,
                           const SDL_FRect& contentRect,
                           const Notebook& notebook);

    void renderChestModal(SDL_Renderer* renderer,
                          int viewW,
                          int viewH,
                          const AssetManager& assets,
                          const Player& player);
    void renderHexAltarModal(SDL_Renderer* renderer,
                             int viewW,
                             int viewH,
                             const HexSystem& hexSystem);

    void drawText(SDL_Renderer* renderer,
                  float x,
                  float y,
                  float scale,
                  ColorRGBA color,
                  const std::string& text) const;
    void drawWrappedText(SDL_Renderer* renderer,
                         float x,
                         float y,
                         float maxWidth,
                         float lineHeight,
                         float scale,
                         ColorRGBA color,
                         const std::string& text) const;
    void drawItemIcon(SDL_Renderer* renderer,
                      const AssetManager& assets,
                      const ItemInstance& item,
                      const SDL_FRect& rect) const;

    UiMode mode_ = UiMode::None;
    MenuTab activeTab_ = MenuTab::Inventory;

    std::size_t selectedInvSlot_ = 0;
    std::size_t selectedNoteIndex_ = 0;
    std::string examineText_;
    std::string modalFeedback_;

    float uiPulseTime_ = 0.0f;
    std::array<std::optional<ItemInstance>, kChestCapacity> chestSlots_{};
};

} // namespace hackathon
