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

namespace hackathon {

class AssetManager;
class AudioManager;
class HexSystem;
struct InteractiveObject;
class Notebook;
class Player;
class Room;

struct HexSelectionRequest {
    InteractiveObject* altar = nullptr;
    std::string hexId;
    Vec2 altarPosition{};
};

enum class UiMode : std::uint8_t {
    None = 0,
    MainMenu,
    TitleIntro,
    PauseMenu,
    ChestStorage,
    HexAltar,
    KeypadPuzzle,
    AlarmChoice,
    DocumentInspect,
    EndingScreen,
};

enum class MenuTab : std::uint8_t {
    Inventory = 0,
    Map = 1,
    Notebook = 2,
    Controls = 3,
};

class UiSystem {
public:
    static constexpr std::size_t kChestCapacity = 12;

    UiSystem() = default;

    void showMainMenu();
    void showTitleIntro();
    void resetForNewRun(bool showIntro);
    void updateVisuals(float deltaSeconds);

    [[nodiscard]] UiMode mode() const { return mode_; }
    [[nodiscard]] bool isBlockingGameplay() const { return mode_ != UiMode::None; }

    void togglePauseMenu();
    void openPauseMenuOnTab(MenuTab tab);
    void openNotebookEntry(const Notebook& notebook, const std::string& documentId);
    void openDocumentInspect(const Notebook& notebook, const std::string& documentId);
    void openChestStorage();
    void openHexAltar(InteractiveObject* altarProp);
    void openKeypadPuzzle(InteractiveObject* keypadProp);
    void openAlarmChoice(InteractiveObject* alarmProp);
    void openEndingScreen();
    void closeAll();

    [[nodiscard]] bool consumeRestartRequest();
    [[nodiscard]] bool consumeQuitRequest();
    [[nodiscard]] bool consumeAlarmActivatedWave(Vec2& outOrigin);
    [[nodiscard]] std::optional<HexSelectionRequest> consumeHexSelectionRequest();
    void onHexActivated(const Player& player);

    void handleEvent(const SDL_Event& event,
                     SDL_Renderer* renderer,
                     Player& player,
                     Room& worldMap,
                     HexSystem& hexSystem,
                     const Notebook& notebook,
                     AudioManager& audio);

    void render(SDL_Renderer* renderer,
                const AssetManager& assets,
                const Player& player,
                const Room& worldMap,
                const HexSystem& hexSystem,
                Notebook& notebook);
    void renderHud(SDL_Renderer* renderer,
                   const AssetManager& assets,
                   const Player& player,
                   const Room& worldMap);

private:
    bool transferItemToChest(ItemInstance& inOutItem);
    void cycleTab(int direction);
    void submitKeypadInput(Room& worldMap, AudioManager& audio);
    void triggerAlarmSelection(Room& worldMap, AudioManager& audio);

    void handlePauseMenuClick(Vec2 mousePos,
                              int viewW,
                              int viewH,
                              Player& player,
                              Room& worldMap,
                              const Notebook& notebook,
                              AudioManager& audio);
    void handleChestClick(Vec2 mousePos,
                          int viewW,
                          int viewH,
                          Player& player,
                          AudioManager& audio);
    void handleHexAltarClick(Vec2 mousePos,
                             int viewW,
                             int viewH,
                             HexSystem& hexSystem,
                             AudioManager& audio);
    void handleKeypadClick(Vec2 mousePos,
                           int viewW,
                           int viewH,
                           Room& worldMap,
                           AudioManager& audio);
    void handleAlarmChoiceClick(Vec2 mousePos,
                                int viewW,
                                int viewH,
                                Room& worldMap,
                                AudioManager& audio);
    void handleEndingScreenClick(Vec2 mousePos, int viewW, int viewH);

    void renderMainMenu(SDL_Renderer* renderer, int viewW, int viewH);
    void renderTitleIntro(SDL_Renderer* renderer, int viewW, int viewH);
    void renderPauseMenu(SDL_Renderer* renderer,
                         int viewW,
                         int viewH,
                         const AssetManager& assets,
                         const Player& player,
                         const Room& worldMap,
                         const HexSystem& hexSystem,
                         Notebook& notebook);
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
                      const Room& worldMap);
    void renderNotebookTab(SDL_Renderer* renderer,
                           const SDL_FRect& contentRect,
                           Notebook& notebook);
    void renderControlsTab(SDL_Renderer* renderer, const SDL_FRect& contentRect);

    void renderChestModal(SDL_Renderer* renderer,
                          int viewW,
                          int viewH,
                          const AssetManager& assets,
                          const Player& player);
    void renderHexAltarModal(SDL_Renderer* renderer,
                             int viewW,
                             int viewH,
                             const HexSystem& hexSystem);
    void renderKeypadModal(SDL_Renderer* renderer, int viewW, int viewH);
    void renderAlarmChoiceModal(SDL_Renderer* renderer, int viewW, int viewH);
    void renderDocumentInspect(SDL_Renderer* renderer, int viewW, int viewH);
    void renderEndingScreen(SDL_Renderer* renderer,
                            int viewW,
                            int viewH,
                            const Room& worldMap,
                            const HexSystem& hexSystem);

    void drawText(SDL_Renderer* renderer,
                  float x,
                  float y,
                  float scale,
                  ColorRGBA color,
                  const std::string& text) const;
    void drawCenteredText(SDL_Renderer* renderer,
                          float centerX,
                          float y,
                          float scale,
                          ColorRGBA color,
                          const std::string& text) const;
    float drawWrappedText(SDL_Renderer* renderer,
                          float x,
                          float y,
                          float maxWidth,
                          float lineHeight,
                          float scale,
                          ColorRGBA color,
                          const std::string& text,
                          bool centerLines = false) const;
    void drawItemIcon(SDL_Renderer* renderer,
                      const AssetManager& assets,
                      const ItemInstance& item,
                      const SDL_FRect& rect) const;

    UiMode mode_ = UiMode::MainMenu;
    MenuTab activeTab_ = MenuTab::Inventory;
    int mainMenuSelection_ = 0;

    std::size_t selectedInvSlot_ = 0;
    std::size_t selectedNoteIndex_ = 0;
    std::string examineText_;
    std::string modalFeedback_;

    InteractiveObject* activeAltar_ = nullptr;
    InteractiveObject* activeKeypad_ = nullptr;
    InteractiveObject* activeAlarm_ = nullptr;
    std::string keypadInput_;
    std::string inspectTitle_;
    std::string inspectContent_;
    bool restartRequested_ = false;
    bool quitRequested_ = false;
    bool alarmWavePending_ = false;
    Vec2 alarmWaveOrigin_{};
    std::optional<HexSelectionRequest> hexSelectionRequest_;

    float uiPulseTime_ = 0.0f;
    std::array<std::optional<ItemInstance>, kChestCapacity> chestSlots_{};
};

} // namespace hackathon
