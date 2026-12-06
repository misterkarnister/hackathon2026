#include "UiSystem.hpp"

#include "AssetManager.hpp"
#include "AudioManager.hpp"
#include "HexSystem.hpp"
#include "Inventory.hpp"
#include "Notebook.hpp"
#include "Player.hpp"
#include "Room.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <vector>

namespace hackathon {

namespace {

SDL_FRect computePanelRect(int viewW, int viewH) {
    const float w = std::min(1060.0f, static_cast<float>(viewW) - 56.0f);
    const float h = std::min(630.0f, static_cast<float>(viewH) - 56.0f);
    return SDL_FRect{
        (static_cast<float>(viewW) - w) * 0.5f,
        (static_cast<float>(viewH) - h) * 0.5f,
        w,
        h,
    };
}

SDL_FRect computeCompactModalRect(int viewW, int viewH, float desiredW, float desiredH) {
    const float w = std::min(desiredW, static_cast<float>(viewW) - 48.0f);
    const float h = std::min(desiredH, static_cast<float>(viewH) - 48.0f);
    return SDL_FRect{
        (static_cast<float>(viewW) - w) * 0.5f,
        (static_cast<float>(viewH) - h) * 0.5f,
        w,
        h,
    };
}

bool pointInRect(Vec2 p, const SDL_FRect& r) {
    return p.x >= r.x && p.x <= (r.x + r.w) && p.y >= r.y && p.y <= (r.y + r.h);
}

struct MainMenuLayout {
    float uiScale = 1.0f;
    SDL_FRect startButton{};
    SDL_FRect quitButton{};
};

MainMenuLayout computeMainMenuLayout(int viewW, int viewH) {
    const float winW = static_cast<float>(viewW);
    const float winH = static_cast<float>(viewH);
    const float uiScale =
        std::clamp(std::min(winW / 1280.0f, winH / 720.0f), 0.75f, 1.15f);
    const float buttonW = 360.0f * uiScale;
    const float buttonH = 62.0f * uiScale;
    const float gap = 22.0f * uiScale;
    const float startY = winH * 0.42f;

    MainMenuLayout layout;
    layout.uiScale = uiScale;
    layout.startButton =
        SDL_FRect{(winW - buttonW) * 0.5f, startY, buttonW, buttonH};
    layout.quitButton =
        SDL_FRect{(winW - buttonW) * 0.5f, startY + buttonH + gap, buttonW, buttonH};
    return layout;
}

std::string elideDebugText(const std::string& text, float maxWidth, float scale) {
    const float charW =
        static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE) * scale;
    if (charW <= 0.0f || maxWidth <= 0.0f) {
        return text;
    }

    const std::size_t maxChars =
        static_cast<std::size_t>(std::floor(maxWidth / charW));
    if (text.size() <= maxChars) {
        return text;
    }
    if (maxChars <= 3) {
        return text.substr(0, maxChars);
    }
    return text.substr(0, maxChars - 2) + "..";
}

float evaluateEkgWave(float phase) {
    phase = phase - std::floor(phase);
    if (phase > 0.10f && phase < 0.18f) {
        const float t = (phase - 0.14f) / 0.04f;
        return 0.18f * std::exp(-t * t * 2.5f);
    }
    if (phase >= 0.22f && phase < 0.25f) {
        const float t = (phase - 0.235f) / 0.015f;
        return -0.22f * std::exp(-t * t * 3.0f);
    }
    if (phase >= 0.25f && phase < 0.30f) {
        const float t = (phase - 0.275f) / 0.016f;
        return 0.95f * std::exp(-t * t * 3.5f);
    }
    if (phase >= 0.30f && phase < 0.34f) {
        const float t = (phase - 0.315f) / 0.015f;
        return -0.34f * std::exp(-t * t * 3.0f);
    }
    if (phase >= 0.42f && phase < 0.56f) {
        const float t = (phase - 0.49f) / 0.05f;
        return 0.26f * std::exp(-t * t * 2.2f);
    }
    return 0.0f;
}

std::string buildExamineDetails(const ItemInstance& item) {
    char stats[160]{};
    switch (item.type) {
        case ItemType::MeleeWeapon:
            std::snprintf(stats,
                          sizeof(stats),
                          " [Obrazenia: %.0f | Zasieg: %.0f px | Wytrzymalosc: %d/%d]",
                          item.damage,
                          item.range,
                          item.durability,
                          item.maxDurability);
            break;
        case ItemType::Pistol:
            std::snprintf(stats,
                          sizeof(stats),
                          " [Obrazenia: %.0f | Zasieg: %.0f px | Magazynek: %d/%d]",
                          item.damage,
                          item.range,
                          item.ammo,
                          item.maxAmmo);
            break;
        case ItemType::PistolAmmo:
            std::snprintf(stats,
                          sizeof(stats),
                          " [Ilosc naboi w paczce: %d/%d]",
                          item.quantity,
                          item.maxStack);
            break;
        case ItemType::Medkit:
            std::snprintf(
                stats, sizeof(stats), " [Przywraca: +%.0f HP]", item.healAmount);
            break;
        case ItemType::Key:
            std::snprintf(
                stats, sizeof(stats), " [Otwiera zamek: %s]", item.keyId.c_str());
            break;
    }
    return item.name + ": " + item.description + stats;
}

} // namespace

void UiSystem::showMainMenu() {
    mode_ = UiMode::MainMenu;
    mainMenuSelection_ = 0;
}

void UiSystem::showTitleIntro() {
    mode_ = UiMode::TitleIntro;
}

void UiSystem::resetForNewRun(bool showIntro) {
    mode_ = showIntro ? UiMode::TitleIntro : UiMode::None;
    activeTab_ = MenuTab::Inventory;
    selectedInvSlot_ = 0;
    selectedNoteIndex_ = 0;
    examineText_.clear();
    modalFeedback_.clear();
    activeAltar_ = nullptr;
    activeKeypad_ = nullptr;
    activeAlarm_ = nullptr;
    keypadInput_.clear();
    restartRequested_ = false;
    quitRequested_ = false;
    alarmWavePending_ = false;
    for (auto& slotOpt : chestSlots_) {
        slotOpt.reset();
    }
}

void UiSystem::updateVisuals(float deltaSeconds) {
    uiPulseTime_ += deltaSeconds;
}

void UiSystem::togglePauseMenu() {
    if (mode_ == UiMode::PauseMenu) {
        closeAll();
    } else {
        activeAltar_ = nullptr;
        activeKeypad_ = nullptr;
        mode_ = UiMode::PauseMenu;
        modalFeedback_.clear();
    }
}

void UiSystem::openPauseMenuOnTab(MenuTab tab) {
    activeAltar_ = nullptr;
    activeKeypad_ = nullptr;
    mode_ = UiMode::PauseMenu;
    activeTab_ = tab;
    modalFeedback_.clear();
}

void UiSystem::openNotebookEntry(const Notebook& notebook,
                                 const std::string& documentId) {
    openPauseMenuOnTab(MenuTab::Notebook);

    const auto& ids = notebook.collectedIds();
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (ids[i] == documentId) {
            selectedNoteIndex_ = i;
            break;
        }
    }
}

void UiSystem::openDocumentInspect(const Notebook& notebook,
                                   const std::string& documentId) {
    const NoteEntry* entry = notebook.findNote(documentId);
    if (entry == nullptr) {
        return;
    }

    activeAltar_ = nullptr;
    activeKeypad_ = nullptr;
    activeAlarm_ = nullptr;
    inspectTitle_ = entry->title;
    inspectContent_ = entry->content;
    mode_ = UiMode::DocumentInspect;
    modalFeedback_.clear();
}

void UiSystem::openChestStorage() {
    activeAltar_ = nullptr;
    activeKeypad_ = nullptr;
    mode_ = UiMode::ChestStorage;
    modalFeedback_ = "Kliknij przedmiot, aby przeniesc miedzy Ekwipunkiem a Skrzynia.";
}

void UiSystem::openHexAltar(InteractiveObject* altarProp) {
    if (altarProp == nullptr || altarProp->used) {
        return;
    }
    activeAltar_ = altarProp;
    activeKeypad_ = nullptr;
    mode_ = UiMode::HexAltar;
    modalFeedback_ = "Ten oltarz oferuje jeden nieodwracalny pakt.";
}

void UiSystem::openKeypadPuzzle(InteractiveObject* keypadProp) {
    if (keypadProp == nullptr) {
        return;
    }
    activeKeypad_ = keypadProp;
    activeAltar_ = nullptr;
    activeAlarm_ = nullptr;
    keypadInput_.clear();
    mode_ = UiMode::KeypadPuzzle;
    modalFeedback_ = keypadProp->solved
                         ? "Zamek zostal juz odblokowany."
                         : "Wprowadz kod z zebranych notatek (cyfry lub mysz).";
}

void UiSystem::openAlarmChoice(InteractiveObject* alarmProp) {
    if (alarmProp == nullptr || alarmProp->used) {
        return;
    }
    activeAlarm_ = alarmProp;
    activeAltar_ = nullptr;
    activeKeypad_ = nullptr;
    mode_ = UiMode::AlarmChoice;
    modalFeedback_.clear();
}

void UiSystem::openEndingScreen() {
    activeAltar_ = nullptr;
    activeKeypad_ = nullptr;
    activeAlarm_ = nullptr;
    restartRequested_ = false;
    quitRequested_ = false;
    mode_ = UiMode::EndingScreen;
    modalFeedback_.clear();
}

bool UiSystem::consumeRestartRequest() {
    const bool req = restartRequested_;
    restartRequested_ = false;
    return req;
}

bool UiSystem::consumeQuitRequest() {
    const bool req = quitRequested_;
    quitRequested_ = false;
    return req;
}

bool UiSystem::consumeAlarmActivatedWave(Vec2& outOrigin) {
    if (!alarmWavePending_) {
        return false;
    }
    outOrigin = alarmWaveOrigin_;
    alarmWavePending_ = false;
    return true;
}

void UiSystem::closeAll() {
    mode_ = UiMode::None;
    activeAltar_ = nullptr;
    activeKeypad_ = nullptr;
    activeAlarm_ = nullptr;
    modalFeedback_.clear();
}

void UiSystem::cycleTab(int direction) {
    const int current = static_cast<int>(activeTab_);
    const int next = (current + direction + 4) % 4;
    activeTab_ = static_cast<MenuTab>(next);
    modalFeedback_.clear();
}

bool UiSystem::transferItemToChest(ItemInstance& inOutItem) {
    if (inOutItem.type == ItemType::PistolAmmo) {
        for (auto& slotOpt : chestSlots_) {
            if (slotOpt.has_value() && slotOpt->type == ItemType::PistolAmmo &&
                slotOpt->quantity < slotOpt->maxStack) {
                const int space = slotOpt->maxStack - slotOpt->quantity;
                const int take = std::min(space, inOutItem.quantity);
                slotOpt->quantity += take;
                inOutItem.quantity -= take;
                if (inOutItem.quantity <= 0) {
                    return true;
                }
            }
        }
    }

    for (auto& slotOpt : chestSlots_) {
        if (!slotOpt.has_value()) {
            slotOpt = inOutItem;
            inOutItem.quantity = 0;
            return true;
        }
    }
    return false;
}

void UiSystem::submitKeypadInput(Room& worldMap, AudioManager& audio) {
    if (activeKeypad_ == nullptr) {
        return;
    }
    if (activeKeypad_->solved) {
        closeAll();
        return;
    }

    audio.playSfx("keypad", 0.75f);
    if (keypadInput_ == activeKeypad_->passCode) {
        activeKeypad_->solved = true;
        worldMap.unlockDoorsByTag(activeKeypad_->targetDoorTag);
        audio.playSfx("door_open", 0.85f);
        closeAll();
    } else {
        modalFeedback_ = "BLEDNY KOD! Sprawdz wskazowki w Notatniku [TAB].";
        keypadInput_.clear();
    }
}

void UiSystem::triggerAlarmSelection(Room& worldMap, AudioManager& audio) {
    if (activeAlarm_ == nullptr || activeAlarm_->used) {
        closeAll();
        return;
    }

    activeAlarm_->used = true;
    worldMap.triggerAlarm(activeAlarm_->lureTargetWorld);
    audio.playSfx("alarm", 1.0f);
    alarmWavePending_ = true;
    alarmWaveOrigin_ = activeAlarm_->position;
    closeAll();
}

void UiSystem::handleEvent(const SDL_Event& event,
                           SDL_Renderer* renderer,
                           Player& player,
                           Room& worldMap,
                           HexSystem& hexSystem,
                           const Notebook& notebook,
                           AudioManager& audio) {
    if (mode_ == UiMode::None) {
        return;
    }

    if (mode_ == UiMode::MainMenu) {
        int viewW = 1280;
        int viewH = 720;
        if (renderer != nullptr) {
            SDL_GetRenderOutputSize(renderer, &viewW, &viewH);
        }
        const MainMenuLayout layout = computeMainMenuLayout(viewW, viewH);

        const auto activateSelection = [&]() {
            if (mainMenuSelection_ == 0) {
                showTitleIntro();
            } else {
                quitRequested_ = true;
            }
        };

        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            const SDL_Keycode key = event.key.key;
            if (key == SDLK_UP || key == SDLK_W) {
                mainMenuSelection_ = 0;
            } else if (key == SDLK_DOWN || key == SDLK_S) {
                mainMenuSelection_ = 1;
            } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                       key == SDLK_SPACE) {
                activateSelection();
            } else if (key == SDLK_ESCAPE) {
                quitRequested_ = true;
            }
        } else if (event.type == SDL_EVENT_MOUSE_MOTION && renderer != nullptr) {
            float rx = event.motion.x;
            float ry = event.motion.y;
            SDL_RenderCoordinatesFromWindow(
                renderer, event.motion.x, event.motion.y, &rx, &ry);
            const Vec2 mousePos{rx, ry};
            if (pointInRect(mousePos, layout.startButton)) {
                mainMenuSelection_ = 0;
            } else if (pointInRect(mousePos, layout.quitButton)) {
                mainMenuSelection_ = 1;
            }
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   event.button.button == SDL_BUTTON_LEFT && renderer != nullptr) {
            float rx = event.button.x;
            float ry = event.button.y;
            SDL_RenderCoordinatesFromWindow(
                renderer, event.button.x, event.button.y, &rx, &ry);
            const Vec2 mousePos{rx, ry};
            if (pointInRect(mousePos, layout.startButton)) {
                mainMenuSelection_ = 0;
                activateSelection();
            } else if (pointInRect(mousePos, layout.quitButton)) {
                mainMenuSelection_ = 1;
                activateSelection();
            }
        }
        return;
    }

    if (mode_ == UiMode::TitleIntro) {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            const SDL_Keycode key = event.key.key;
            if (key == SDLK_RETURN || key == SDLK_SPACE || key == SDLK_E ||
                key == SDLK_TAB || key == SDLK_ESCAPE) {
                closeAll();
            }
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   event.button.button == SDL_BUTTON_LEFT) {
            closeAll();
        }
        return;
    }

    if (mode_ == UiMode::EndingScreen) {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (event.key.key == SDLK_R) {
                restartRequested_ = true;
            } else if (event.key.key == SDLK_ESCAPE) {
                quitRequested_ = true;
            }
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   event.button.button == SDL_BUTTON_LEFT && renderer != nullptr) {
            float rx = event.button.x;
            float ry = event.button.y;
            SDL_RenderCoordinatesFromWindow(renderer, event.button.x, event.button.y, &rx, &ry);
            int viewW = 1280;
            int viewH = 720;
            SDL_GetRenderOutputSize(renderer, &viewW, &viewH);
            handleEndingScreenClick(Vec2{rx, ry}, viewW, viewH);
        }
        return;
    }

    if (mode_ == UiMode::AlarmChoice && event.type == SDL_EVENT_KEY_DOWN &&
        !event.key.repeat) {
        const SDL_Keycode key = event.key.key;
        if (key == SDLK_1 || key == SDLK_KP_1) {
            triggerAlarmSelection(worldMap, audio);
            return;
        }
        if (key == SDLK_2 || key == SDLK_KP_2 || key == SDLK_ESCAPE ||
            key == SDLK_TAB || key == SDLK_E) {
            closeAll();
            return;
        }
    }

    if (mode_ == UiMode::DocumentInspect) {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            const SDL_Keycode key = event.key.key;
            if (key == SDLK_E || key == SDLK_ESCAPE || key == SDLK_TAB ||
                key == SDLK_RETURN || key == SDLK_SPACE) {
                closeAll();
            }
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   event.button.button == SDL_BUTTON_LEFT) {
            closeAll();
        }
        return;
    }

    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        const SDL_Keycode key = event.key.key;

        if (key == SDLK_TAB || key == SDLK_ESCAPE) {
            closeAll();
            return;
        }

        if (mode_ == UiMode::KeypadPuzzle) {
            if (key >= SDLK_0 && key <= SDLK_9) {
                if (activeKeypad_ != nullptr && !activeKeypad_->solved &&
                    keypadInput_.size() < activeKeypad_->passCode.size()) {
                    keypadInput_.push_back(static_cast<char>('0' + (key - SDLK_0)));
                    audio.playSfx("keypad", 0.55f);
                }
                return;
            }
            if (key >= SDLK_KP_1 && key <= SDLK_KP_9) {
                if (activeKeypad_ != nullptr && !activeKeypad_->solved &&
                    keypadInput_.size() < activeKeypad_->passCode.size()) {
                    keypadInput_.push_back(static_cast<char>('1' + (key - SDLK_KP_1)));
                    audio.playSfx("keypad", 0.55f);
                }
                return;
            }
            if (key == SDLK_KP_0) {
                if (activeKeypad_ != nullptr && !activeKeypad_->solved &&
                    keypadInput_.size() < activeKeypad_->passCode.size()) {
                    keypadInput_.push_back('0');
                    audio.playSfx("keypad", 0.55f);
                }
                return;
            }
            if (key == SDLK_BACKSPACE) {
                if (!keypadInput_.empty()) {
                    keypadInput_.pop_back();
                }
                audio.playSfx("keypad", 0.50f);
                return;
            }
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                submitKeypadInput(worldMap, audio);
                return;
            }
        }

        if (mode_ == UiMode::ChestStorage || mode_ == UiMode::HexAltar) {
            if (key == SDLK_E) {
                closeAll();
                return;
            }
        }

        if (mode_ == UiMode::PauseMenu) {
            if (key == SDLK_Q) {
                cycleTab(-1);
                return;
            }
            if (key == SDLK_E) {
                cycleTab(1);
                return;
            }

            if (activeTab_ == MenuTab::Notebook) {
                const std::size_t count = notebook.collectedIds().size();
                if (count > 0) {
                    if (key == SDLK_W || key == SDLK_UP) {
                        selectedNoteIndex_ = (selectedNoteIndex_ + count - 1) % count;
                        audio.playSfx("read_note", 0.55f);
                    } else if (key == SDLK_S || key == SDLK_DOWN) {
                        selectedNoteIndex_ = (selectedNoteIndex_ + 1) % count;
                        audio.playSfx("read_note", 0.55f);
                    }
                }
            } else if (activeTab_ == MenuTab::Inventory) {
                const std::size_t capacity =
                    std::max<std::size_t>(1, player.inventory().capacity());
                if (selectedInvSlot_ >= capacity) {
                    selectedInvSlot_ = capacity - 1;
                }
                if (key == SDLK_A || key == SDLK_LEFT) {
                    selectedInvSlot_ = (selectedInvSlot_ + capacity - 1) % capacity;
                } else if (key == SDLK_D || key == SDLK_RIGHT) {
                    selectedInvSlot_ = (selectedInvSlot_ + 1) % capacity;
                } else if (key == SDLK_W || key == SDLK_UP || key == SDLK_S ||
                           key == SDLK_DOWN) {
                    selectedInvSlot_ = (selectedInvSlot_ + 3) % capacity;
                } else if (key == SDLK_RETURN || key == SDLK_SPACE) {
                    std::string fb;
                    player.inventory().equipOrUseSlot(selectedInvSlot_, player, fb);
                    modalFeedback_ = fb;
                }
            }
        }
    }

    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.button.button == SDL_BUTTON_LEFT && renderer != nullptr) {
        float rx = event.button.x;
        float ry = event.button.y;
        SDL_RenderCoordinatesFromWindow(renderer, event.button.x, event.button.y, &rx, &ry);
        int viewW = 1280;
        int viewH = 720;
        SDL_GetRenderOutputSize(renderer, &viewW, &viewH);

        const Vec2 clickPos{rx, ry};
        switch (mode_) {
            case UiMode::PauseMenu:
                handlePauseMenuClick(clickPos, viewW, viewH, player, worldMap, notebook, audio);
                break;
            case UiMode::ChestStorage:
                handleChestClick(clickPos, viewW, viewH, player, audio);
                break;
            case UiMode::HexAltar:
                handleHexAltarClick(
                    clickPos, viewW, viewH, player, worldMap, hexSystem, audio);
                break;
            case UiMode::KeypadPuzzle:
                handleKeypadClick(clickPos, viewW, viewH, worldMap, audio);
                break;
            case UiMode::AlarmChoice:
                handleAlarmChoiceClick(clickPos, viewW, viewH, worldMap, audio);
                break;
            case UiMode::None:
            case UiMode::MainMenu:
            case UiMode::TitleIntro:
            case UiMode::EndingScreen:
            case UiMode::DocumentInspect:
                break;
        }
    }
}

void UiSystem::handlePauseMenuClick(Vec2 mousePos,
                                    int viewW,
                                    int viewH,
                                    Player& player,
                                    Room& worldMap,
                                    const Notebook& notebook,
                                    AudioManager& audio) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);

    const SDL_FRect closeBtn{panel.x + panel.w - 118.0f, panel.y + 12.0f, 104.0f, 34.0f};
    if (pointInRect(mousePos, closeBtn)) {
        closeAll();
        return;
    }

    const float tabW = 178.0f;
    for (int t = 0; t < 4; ++t) {
        const SDL_FRect tabRect{
            panel.x + 20.0f + static_cast<float>(t) * (tabW + 10.0f),
            panel.y + 12.0f,
            tabW,
            38.0f,
        };
        if (pointInRect(mousePos, tabRect)) {
            activeTab_ = static_cast<MenuTab>(t);
            modalFeedback_.clear();
            return;
        }
    }

    const SDL_FRect contentRect{
        panel.x + 20.0f,
        panel.y + 62.0f,
        panel.w - 40.0f,
        panel.h - 82.0f,
    };

    if (activeTab_ == MenuTab::Inventory) {
        constexpr float kCellSize = 86.0f;
        constexpr float kCellGap = 12.0f;
        const float gridX = contentRect.x + 16.0f;
        const float gridY = contentRect.y + 178.0f;
        const std::size_t capacity =
            std::max<std::size_t>(1, player.inventory().capacity());
        if (selectedInvSlot_ >= capacity) {
            selectedInvSlot_ = capacity - 1;
        }

        for (std::size_t i = 0; i < capacity; ++i) {
            const std::size_t col = i % 3;
            const std::size_t row = i / 3;
            const SDL_FRect cellRect{
                gridX + static_cast<float>(col) * (kCellSize + kCellGap),
                gridY + static_cast<float>(row) * (kCellSize + kCellGap),
                kCellSize,
                kCellSize,
            };
            if (pointInRect(mousePos, cellRect)) {
                selectedInvSlot_ = i;
                const auto& slotOpt = player.inventory().slot(i);
                if (slotOpt.has_value()) {
                    examineText_ = slotOpt->name + " - " + slotOpt->description;
                } else {
                    examineText_.clear();
                }
                return;
            }
        }

        const float btnY = gridY + 2.0f * (kCellSize + kCellGap) + 8.0f;
        const SDL_FRect useBtn{gridX, btnY, 136.0f, 36.0f};
        const SDL_FRect examBtn{gridX + 146.0f, btnY, 92.0f, 36.0f};
        const SDL_FRect dropBtn{gridX + 248.0f, btnY, 92.0f, 36.0f};

        if (pointInRect(mousePos, useBtn)) {
            std::string fb;
            if (player.inventory().equipOrUseSlot(selectedInvSlot_, player, fb)) {
                modalFeedback_ = fb;
            } else {
                modalFeedback_ = fb.empty() ? "Slot jest pusty" : fb;
            }
            return;
        }

        if (pointInRect(mousePos, examBtn)) {
            const auto& slotOpt = player.inventory().slot(selectedInvSlot_);
            if (slotOpt.has_value()) {
                examineText_ = buildExamineDetails(*slotOpt);
            } else {
                examineText_ = "Ten slot ekwipunku jest pusty.";
            }
            return;
        }

        if (pointInRect(mousePos, dropBtn)) {
            if (auto dropped = player.inventory().dropSlot(selectedInvSlot_);
                dropped.has_value()) {
                modalFeedback_ = "Wyrzucono na ziemie: " + dropped->name;
                worldMap.spawnGroundItem(player.position(), *dropped);
                examineText_.clear();
            } else {
                modalFeedback_ = "Brak przedmiotu do wyrzucenia.";
            }
            return;
        }
    } else if (activeTab_ == MenuTab::Notebook) {
        const auto& ids = notebook.collectedIds();
        const float listX = contentRect.x + 12.0f;
        const float listY = contentRect.y + 44.0f;
        const float rowH = 40.0f;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const SDL_FRect rowRect{
                listX,
                listY + static_cast<float>(i) * (rowH + 6.0f),
                310.0f,
                rowH,
            };
            if (pointInRect(mousePos, rowRect)) {
                selectedNoteIndex_ = i;
                audio.playSfx("read_note", 0.55f);
                return;
            }
        }
    }
}

void UiSystem::handleChestClick(Vec2 mousePos,
                                int viewW,
                                int viewH,
                                Player& player,
                                AudioManager& audio) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);
    const SDL_FRect closeBtn{panel.x + panel.w - 130.0f, panel.y + 14.0f, 114.0f, 34.0f};
    if (pointInRect(mousePos, closeBtn)) {
        closeAll();
        return;
    }

    constexpr float kCell = 82.0f;
    constexpr float kGap = 12.0f;
    const float invX = panel.x + 42.0f;
    const float invY = panel.y + 132.0f;

    for (std::size_t i = 0; i < player.inventory().capacity(); ++i) {
        const SDL_FRect r{
            invX + static_cast<float>(i % 3) * (kCell + kGap),
            invY + static_cast<float>(i / 3) * (kCell + kGap),
            kCell,
            kCell,
        };
        if (pointInRect(mousePos, r)) {
            const auto& slotOpt = player.inventory().slot(i);
            if (!slotOpt.has_value()) {
                return;
            }
            ItemInstance moving = *slotOpt;
            const std::string itemName = moving.name;
            if (transferItemToChest(moving)) {
                player.inventory().dropSlot(i);
                modalFeedback_ = "Schowano do Skrzyni: " + itemName;
            } else {
                if (moving.quantity != slotOpt->quantity) {
                    auto taken = player.inventory().dropSlot(i);
                    if (taken.has_value()) {
                        taken->quantity = moving.quantity;
                        (void)player.inventory().tryAddItem(*taken);
                    }
                    modalFeedback_ = "Czesciowo przeniesiono amunicje (Skrzynia pelna).";
                } else {
                    modalFeedback_ = "Skrzynia jest pelna!";
                }
            }
            return;
        }
    }

    const float chestX = panel.x + panel.w - 42.0f - (4.0f * kCell + 3.0f * kGap);
    const float chestY = panel.y + 132.0f;

    for (std::size_t j = 0; j < kChestCapacity; ++j) {
        const SDL_FRect r{
            chestX + static_cast<float>(j % 4) * (kCell + kGap),
            chestY + static_cast<float>(j / 4) * (kCell + kGap),
            kCell,
            kCell,
        };
        if (pointInRect(mousePos, r) && chestSlots_[j].has_value()) {
            ItemInstance moving = *chestSlots_[j];
            const std::string itemName = moving.name;
            if (player.inventory().transferIn(moving)) {
                chestSlots_[j].reset();
                audio.playSfx("item_pickup", 0.75f);
                modalFeedback_ = "Wyjeto ze Skrzyni: " + itemName;
            } else {
                chestSlots_[j]->quantity = moving.quantity;
                modalFeedback_ =
                    "Ekwipunek gracza jest pelny [" +
                    std::to_string(player.inventory().occupiedCount()) + "/" +
                    std::to_string(player.inventory().capacity()) + "]!";
            }
            return;
        }
    }
}

void UiSystem::handleHexAltarClick(Vec2 mousePos,
                                   int viewW,
                                   int viewH,
                                   Player& player,
                                   Room& worldMap,
                                   HexSystem& hexSystem,
                                   AudioManager& audio) {
    const SDL_FRect panel = computeCompactModalRect(viewW, viewH, 740.0f, 380.0f);

    const SDL_FRect acceptBtn{panel.x + 110.0f, panel.y + panel.h - 76.0f, 230.0f, 46.0f};
    const SDL_FRect leaveBtn{
        panel.x + panel.w - 340.0f, panel.y + panel.h - 76.0f, 230.0f, 46.0f};

    if (pointInRect(mousePos, leaveBtn)) {
        closeAll();
        return;
    }

    if (pointInRect(mousePos, acceptBtn) && activeAltar_ != nullptr &&
        !activeAltar_->used) {
        const Vec2 altarPos = activeAltar_->position;
        if (hexSystem.activateHex(activeAltar_->linkedHexId)) {
            player.recalculateHexEffects(hexSystem);

            // A shrinking backpack (Pakt Zmiazdzonej Dloni) drops the surplus
            // beneath the altar instead of silently destroying it.
            std::vector<ItemInstance> overflow =
                player.inventory().takeOverflowItems();
            for (std::size_t i = 0; i < overflow.size(); ++i) {
                const float ox =
                    (i % 2 == 0 ? -1.0f : 1.0f) *
                    (24.0f + 10.0f * static_cast<float>(i / 2));
                const float oy = 26.0f + 7.0f * static_cast<float>(i);
                worldMap.spawnGroundItem(altarPos + Vec2{ox, oy}, overflow[i]);
            }
            selectedInvSlot_ = std::min(
                selectedInvSlot_, player.inventory().capacity() - 1);

            audio.playSfx("hex", 0.90f);
            audio.playSfx("hex_accepted", 0.90f);
            activeAltar_->used = true;
            closeAll();
        } else {
            activeAltar_->used = true;
            closeAll();
        }
    }
}

void UiSystem::handleKeypadClick(Vec2 mousePos,
                                 int viewW,
                                 int viewH,
                                 Room& worldMap,
                                 AudioManager& audio) {
    const SDL_FRect panel = computeCompactModalRect(viewW, viewH, 420.0f, 490.0f);
    const SDL_FRect closeBtn{panel.x + panel.w - 106.0f, panel.y + 12.0f, 92.0f, 30.0f};
    if (pointInRect(mousePos, closeBtn)) {
        closeAll();
        return;
    }

    if (activeKeypad_ == nullptr || activeKeypad_->solved) {
        return;
    }

    constexpr const char* kButtons[12] = {
        "1", "2", "3",
        "4", "5", "6",
        "7", "8", "9",
        "CLR", "0", "OK",
    };

    constexpr float kBtnW = 96.0f;
    constexpr float kBtnH = 58.0f;
    constexpr float kGap = 12.0f;
    const float gridW = 3.0f * kBtnW + 2.0f * kGap;
    const float startX = panel.x + (panel.w - gridW) * 0.5f;
    const float startY = panel.y + 158.0f;

    for (int i = 0; i < 12; ++i) {
        const SDL_FRect btn{
            startX + static_cast<float>(i % 3) * (kBtnW + kGap),
            startY + static_cast<float>(i / 3) * (kBtnH + kGap),
            kBtnW,
            kBtnH,
        };
        if (!pointInRect(mousePos, btn)) {
            continue;
        }

        if (i == 9) {
            keypadInput_.clear();
            audio.playSfx("keypad", 0.50f);
        } else if (i == 11) {
            submitKeypadInput(worldMap, audio);
        } else {
            const char digit = kButtons[i][0];
            if (keypadInput_.size() < activeKeypad_->passCode.size()) {
                keypadInput_.push_back(digit);
            }
            audio.playSfx("keypad", 0.55f);
        }
        return;
    }
}

void UiSystem::handleAlarmChoiceClick(Vec2 mousePos,
                                      int viewW,
                                      int viewH,
                                      Room& worldMap,
                                      AudioManager& audio) {
    const SDL_FRect panel = computeCompactModalRect(viewW, viewH, 700.0f, 350.0f);
    const SDL_FRect triggerBtn{panel.x + 56.0f, panel.y + panel.h - 76.0f, 270.0f, 46.0f};
    const SDL_FRect silentBtn{
        panel.x + panel.w - 326.0f, panel.y + panel.h - 76.0f, 270.0f, 46.0f};

    if (pointInRect(mousePos, triggerBtn)) {
        triggerAlarmSelection(worldMap, audio);
    } else if (pointInRect(mousePos, silentBtn)) {
        closeAll();
    }
}

void UiSystem::handleEndingScreenClick(Vec2 mousePos, int viewW, int viewH) {
    const float winW = static_cast<float>(viewW);
    const float winH = static_cast<float>(viewH);
    const float uiScale =
        std::clamp(std::min(winW / 1280.0f, winH / 720.0f), 0.75f, 1.15f);
    const SDL_FRect card =
        computeCompactModalRect(viewW, viewH, 860.0f * uiScale, 540.0f * uiScale);

    const float btnW = 240.0f * uiScale;
    const float btnH = 44.0f * uiScale;
    const float gap = 28.0f * uiScale;
    const float totalW = 2.0f * btnW + gap;
    const float startX = card.x + (card.w - totalW) * 0.5f;
    const float btnY = card.y + card.h - 68.0f * uiScale;

    const SDL_FRect restartBtn{startX, btnY, btnW, btnH};
    const SDL_FRect quitBtn{startX + btnW + gap, btnY, btnW, btnH};

    if (pointInRect(mousePos, restartBtn)) {
        restartRequested_ = true;
    } else if (pointInRect(mousePos, quitBtn)) {
        quitRequested_ = true;
    }
}

void UiSystem::drawText(SDL_Renderer* renderer,
                        float x,
                        float y,
                        float scale,
                        ColorRGBA color,
                        const std::string& text) const {
    if (renderer == nullptr || text.empty() || scale <= 0.0f) {
        return;
    }

    float prevScaleX = 1.0f;
    float prevScaleY = 1.0f;
    SDL_GetRenderScale(renderer, &prevScaleX, &prevScaleY);

    SDL_SetRenderScale(renderer, prevScaleX * scale, prevScaleY * scale);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, color.a);
    SDL_RenderDebugText(renderer, (x + 1.5f) / scale, (y + 1.5f) / scale, text.c_str());

    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer, x / scale, y / scale, text.c_str());

    SDL_SetRenderScale(renderer, prevScaleX, prevScaleY);
}

void UiSystem::drawCenteredText(SDL_Renderer* renderer,
                                float centerX,
                                float y,
                                float scale,
                                ColorRGBA color,
                                const std::string& text) const {
    const float textW =
        static_cast<float>(text.size()) *
        static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE) * scale;
    drawText(renderer, std::floor(centerX - textW * 0.5f), std::floor(y), scale, color, text);
}

float UiSystem::drawWrappedText(SDL_Renderer* renderer,
                                float x,
                                float y,
                                float maxWidth,
                                float lineHeight,
                                float scale,
                                ColorRGBA color,
                                const std::string& text,
                                bool centerLines) const {
    const float charW =
        static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE) * scale;
    const std::size_t maxChars =
        static_cast<std::size_t>(std::max(10.0f, std::floor(maxWidth / std::max(1.0f, charW))));

    auto emitLine = [&](const std::string& lineStr, float lineY) {
        if (centerLines) {
            drawCenteredText(renderer, x + maxWidth * 0.5f, lineY, scale, color, lineStr);
        } else {
            drawText(renderer, x, lineY, scale, color, lineStr);
        }
    };

    std::istringstream paragraphStream(text);
    std::string paragraph;
    float cursorY = y;

    while (std::getline(paragraphStream, paragraph, '\n')) {
        if (paragraph.empty()) {
            cursorY += lineHeight * 0.60f;
            continue;
        }

        std::istringstream wordStream(paragraph);
        std::string word;
        std::string line;

        while (wordStream >> word) {
            if (line.empty()) {
                line = word;
            } else if (line.size() + 1 + word.size() <= maxChars) {
                line += ' ';
                line += word;
            } else {
                emitLine(line, cursorY);
                cursorY += lineHeight;
                line = word;
            }
        }

        if (!line.empty()) {
            emitLine(line, cursorY);
            cursorY += lineHeight;
        }
    }

    return cursorY;
}

void UiSystem::drawItemIcon(SDL_Renderer* renderer,
                            const AssetManager& assets,
                            const ItemInstance& item,
                            const SDL_FRect& rect) const {
    if (const Texture* tex = assets.getTexture(item.textureKey());
        tex != nullptr && tex->valid()) {
        tex->render(renderer, rect);
        return;
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    switch (item.type) {
        case ItemType::MeleeWeapon: {
            const SDL_FRect shaft{
                rect.x + rect.w * 0.15f,
                rect.y + rect.h * 0.36f,
                rect.w * 0.70f,
                rect.h * 0.28f,
            };
            const SDL_FRect head{
                rect.x + rect.w * 0.68f,
                rect.y + rect.h * 0.24f,
                rect.w * 0.20f,
                rect.h * 0.52f,
            };
            SDL_SetRenderDrawColor(renderer, 154, 160, 172, 255);
            SDL_RenderFillRect(renderer, &shaft);
            SDL_SetRenderDrawColor(renderer, 118, 86, 68, 255);
            SDL_RenderFillRect(renderer, &head);
            break;
        }
        case ItemType::Pistol: {
            const SDL_FRect slide{
                rect.x + rect.w * 0.16f,
                rect.y + rect.h * 0.26f,
                rect.w * 0.68f,
                rect.h * 0.26f,
            };
            const SDL_FRect grip{
                rect.x + rect.w * 0.22f,
                rect.y + rect.h * 0.48f,
                rect.w * 0.26f,
                rect.h * 0.34f,
            };
            SDL_SetRenderDrawColor(renderer, 92, 102, 118, 255);
            SDL_RenderFillRect(renderer, &slide);
            SDL_SetRenderDrawColor(renderer, 58, 52, 48, 255);
            SDL_RenderFillRect(renderer, &grip);
            break;
        }
        case ItemType::PistolAmmo: {
            const SDL_FRect box{
                rect.x + rect.w * 0.18f,
                rect.y + rect.h * 0.25f,
                rect.w * 0.64f,
                rect.h * 0.52f,
            };
            const SDL_FRect strip{
                rect.x + rect.w * 0.24f,
                rect.y + rect.h * 0.32f,
                rect.w * 0.52f,
                rect.h * 0.18f,
            };
            SDL_SetRenderDrawColor(renderer, 76, 94, 68, 255);
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 224, 186, 84, 255);
            SDL_RenderFillRect(renderer, &strip);
            break;
        }
        case ItemType::Medkit: {
            const SDL_FRect pouch{
                rect.x + rect.w * 0.16f,
                rect.y + rect.h * 0.20f,
                rect.w * 0.68f,
                rect.h * 0.60f,
            };
            const SDL_FRect crossH{
                rect.x + rect.w * 0.30f,
                rect.y + rect.h * 0.43f,
                rect.w * 0.40f,
                rect.h * 0.14f,
            };
            const SDL_FRect crossV{
                rect.x + rect.w * 0.43f,
                rect.y + rect.h * 0.30f,
                rect.w * 0.14f,
                rect.h * 0.40f,
            };
            SDL_SetRenderDrawColor(renderer, 224, 228, 232, 255);
            SDL_RenderFillRect(renderer, &pouch);
            SDL_SetRenderDrawColor(renderer, 52, 168, 92, 255);
            SDL_RenderFillRect(renderer, &crossH);
            SDL_RenderFillRect(renderer, &crossV);
            break;
        }
        case ItemType::Key: {
            const SDL_FRect bow{
                rect.x + rect.w * 0.16f,
                rect.y + rect.h * 0.30f,
                rect.w * 0.30f,
                rect.h * 0.40f,
            };
            const SDL_FRect blade{
                rect.x + rect.w * 0.44f,
                rect.y + rect.h * 0.42f,
                rect.w * 0.40f,
                rect.h * 0.14f,
            };
            SDL_SetRenderDrawColor(renderer, 232, 192, 72, 255);
            SDL_RenderFillRect(renderer, &bow);
            SDL_RenderFillRect(renderer, &blade);
            break;
        }
    }
}

void UiSystem::renderHud(SDL_Renderer* renderer,
                         const AssetManager& assets,
                         const Player& player,
                         const Room& worldMap) {
    if (renderer == nullptr) {
        return;
    }

    int viewW = 1280;
    int viewH = 720;
    SDL_GetRenderOutputSize(renderer, &viewW, &viewH);

    const float winW = static_cast<float>(viewW);
    const float winH = static_cast<float>(viewH);
    const float uiScale = std::clamp(std::min(winW / 1280.0f, winH / 720.0f), 0.75f, 1.15f);
    const float margin = 16.0f * uiScale;
    const float bottomY = winH - margin;

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    // Bottom-left: health and equipped weapon status.
    const float leftW = 258.0f * uiScale;
    const float leftH = 84.0f * uiScale;
    const SDL_FRect leftPanel{margin, bottomY - leftH, leftW, leftH};
    SDL_SetRenderDrawColor(renderer, 6, 9, 14, 195);
    SDL_RenderFillRect(renderer, &leftPanel);
    SDL_SetRenderDrawColor(renderer, 78, 90, 110, 220);
    SDL_RenderRect(renderer, &leftPanel);

    const PlayerSenses& senses = player.senses();
    const float hpRatio =
        std::clamp(senses.health / std::max(1.0f, senses.maxHealth), 0.0f, 1.0f);

    char hpLabel[48]{};
    std::snprintf(hpLabel, sizeof(hpLabel), "HP %.0f / %.0f", senses.health, senses.maxHealth);
    drawText(renderer,
             leftPanel.x + 10.0f * uiScale,
             leftPanel.y + 8.0f * uiScale,
             1.35f * uiScale,
             ColorRGBA{220, 228, 238, 255},
             hpLabel);

    const SDL_FRect hpBarBg{
        leftPanel.x + 10.0f * uiScale,
        leftPanel.y + 28.0f * uiScale,
        leftPanel.w - 20.0f * uiScale,
        13.0f * uiScale,
    };
    SDL_SetRenderDrawColor(renderer, 18, 20, 26, 255);
    SDL_RenderFillRect(renderer, &hpBarBg);
    SDL_SetRenderDrawColor(renderer, 92, 100, 114, 255);
    SDL_RenderRect(renderer, &hpBarBg);

    ColorRGBA hpColor{66, 206, 112, 255};
    if (hpRatio < 0.30f) {
        hpColor = ColorRGBA{232, 64, 70, 255};
    } else if (hpRatio < 0.60f) {
        hpColor = ColorRGBA{236, 180, 62, 255};
    }
    const SDL_FRect hpBarFill{
        hpBarBg.x + 2.0f * uiScale,
        hpBarBg.y + 2.0f * uiScale,
        (hpBarBg.w - 4.0f * uiScale) * hpRatio,
        hpBarBg.h - 4.0f * uiScale,
    };
    if (hpBarFill.w > 0.0f) {
        SDL_SetRenderDrawColor(renderer, hpColor.r, hpColor.g, hpColor.b, 255);
        SDL_RenderFillRect(renderer, &hpBarFill);
    }

    std::string weaponLabel = "BRAK BRONI";
    ColorRGBA weaponColor{150, 158, 172, 255};
    if (player.isReloading()) {
        char reloadText[64]{};
        std::snprintf(reloadText,
                      sizeof(reloadText),
                      "PRZELADOWANIE... %d%%",
                      static_cast<int>(player.reloadProgress() * 100.0f));
        weaponLabel = reloadText;
        weaponColor = ColorRGBA{246, 184, 92, 255};
    } else if (const ItemInstance* equipped = player.inventory().equippedItem();
               equipped != nullptr) {
        char weaponText[96]{};
        if (equipped->type == ItemType::Pistol) {
            const int totalAmmo =
                equipped->ammo + player.inventory().totalReservePistolAmmo();
            std::snprintf(
                weaponText, sizeof(weaponText), "AMMO %d / %d", equipped->ammo, totalAmmo);
            weaponColor = ColorRGBA{246, 214, 124, 255};
        } else if (equipped->type == ItemType::MeleeWeapon) {
            std::snprintf(weaponText,
                          sizeof(weaponText),
                          "DUR %d / %d",
                          equipped->durability,
                          equipped->maxDurability);
            weaponColor = ColorRGBA{190, 214, 238, 255};
        }
        if (weaponText[0] != '\0') {
            weaponLabel = weaponText;
        }
    }
    drawText(renderer,
             leftPanel.x + 10.0f * uiScale,
             leftPanel.y + 52.0f * uiScale,
             1.35f * uiScale,
             weaponColor,
             weaponLabel);

    // Bottom-center: quick inventory slots.
    const Inventory& inventory = player.inventory();
    const std::size_t invCapacity = std::max<std::size_t>(1, inventory.capacity());
    const float slotSize = 40.0f * uiScale;
    const float slotGap = 5.0f * uiScale;
    const float invW =
        static_cast<float>(invCapacity) * slotSize +
        static_cast<float>(invCapacity - 1) * slotGap;
    const float invX = (winW - invW) * 0.5f;
    const float invY = bottomY - slotSize;
    const SDL_FRect invPanel{
        invX - 7.0f * uiScale,
        invY - 7.0f * uiScale,
        invW + 14.0f * uiScale,
        slotSize + 14.0f * uiScale,
    };
    SDL_SetRenderDrawColor(renderer, 6, 9, 14, 195);
    SDL_RenderFillRect(renderer, &invPanel);
    SDL_SetRenderDrawColor(renderer, 78, 90, 110, 220);
    SDL_RenderRect(renderer, &invPanel);

    const std::optional<std::size_t> equippedSlot = inventory.equippedSlot();
    for (std::size_t i = 0; i < invCapacity; ++i) {
        const SDL_FRect slotRect{
            invX + static_cast<float>(i) * (slotSize + slotGap),
            invY,
            slotSize,
            slotSize,
        };
        const bool isEquipped = equippedSlot.has_value() && *equippedSlot == i;
        SDL_SetRenderDrawColor(
            renderer, isEquipped ? 42 : 20, isEquipped ? 38 : 24, isEquipped ? 18 : 32, 255);
        SDL_RenderFillRect(renderer, &slotRect);
        SDL_SetRenderDrawColor(renderer,
                               isEquipped ? 246 : 86,
                               isEquipped ? 196 : 96,
                               isEquipped ? 92 : 114,
                               255);
        SDL_RenderRect(renderer, &slotRect);

        const auto& slotOpt = inventory.slot(i);
        if (slotOpt.has_value()) {
            const SDL_FRect iconRect{
                slotRect.x + 4.0f * uiScale,
                slotRect.y + 4.0f * uiScale,
                slotRect.w - 8.0f * uiScale,
                slotRect.h - 8.0f * uiScale,
            };
            drawItemIcon(renderer, assets, *slotOpt, iconRect);

            if (slotOpt->type == ItemType::PistolAmmo) {
                char stackText[16]{};
                std::snprintf(stackText, sizeof(stackText), "%d", slotOpt->quantity);
                drawText(renderer,
                         slotRect.x + slotRect.w - 11.0f * uiScale,
                         slotRect.y + slotRect.h - 11.0f * uiScale,
                         1.0f * uiScale,
                         ColorRGBA{240, 230, 190, 255},
                         stackText);
            }
        }

        char slotNumber[4]{};
        std::snprintf(slotNumber, sizeof(slotNumber), "%d", static_cast<int>(i) + 1);
        drawText(renderer,
                 slotRect.x + 3.0f * uiScale,
                 slotRect.y + 2.0f * uiScale,
                 1.0f * uiScale,
                 isEquipped ? ColorRGBA{255, 220, 130, 255}
                            : ColorRGBA{135, 145, 162, 255},
                 slotNumber);
    }

    // Bottom-right: current zone name.
    std::string roomName = worldMap.name();
    if (const RoomZone* zone = worldMap.findZoneAt(player.position()); zone != nullptr) {
        roomName = zone->name;
    }
    const std::string roomLabel = roomName;
    const float roomTextScale = 1.35f * uiScale;
    const float roomTextWidth =
        static_cast<float>(roomLabel.size()) *
        static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE) * roomTextScale;
    const SDL_FRect roomPanel{
        winW - margin - roomTextWidth - 20.0f * uiScale,
        bottomY - 28.0f * uiScale,
        roomTextWidth + 20.0f * uiScale,
        28.0f * uiScale,
    };
    SDL_SetRenderDrawColor(renderer, 6, 9, 14, 195);
    SDL_RenderFillRect(renderer, &roomPanel);
    SDL_SetRenderDrawColor(renderer, 78, 90, 110, 220);
    SDL_RenderRect(renderer, &roomPanel);
    drawText(renderer,
             roomPanel.x + 10.0f * uiScale,
             roomPanel.y + 8.0f * uiScale,
             roomTextScale,
             ColorRGBA{218, 226, 238, 255},
             roomLabel);
}

void UiSystem::renderMainMenu(SDL_Renderer* renderer, int viewW, int viewH) {
    const float winW = static_cast<float>(viewW);
    const float winH = static_cast<float>(viewH);
    const MainMenuLayout layout = computeMainMenuLayout(viewW, viewH);
    const float uiScale = layout.uiScale;

    // Keep the slowly panning map visible but subdued behind the menu.
    const SDL_FRect full{0.0f, 0.0f, winW, winH};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 4, 6, 11, 118);
    SDL_RenderFillRect(renderer, &full);

    // Title
    const float titleScale = 6.4f * uiScale;
    const float titleY = winH * 0.135f;
    drawCenteredText(renderer,
                     winW * 0.5f,
                     titleY,
                     titleScale,
                     ColorRGBA{236, 70, 78, 255},
                     "Cost Lab");

    const float dividerW = 360.0f * uiScale;
    const float dividerY = titleY + 78.0f * uiScale;
    SDL_SetRenderDrawColor(renderer, 132, 42, 50, 210);
    SDL_RenderLine(renderer,
                   winW * 0.5f - dividerW * 0.5f,
                   dividerY,
                   winW * 0.5f + dividerW * 0.5f,
                   dividerY);

    const auto drawMenuButton = [&](const SDL_FRect& rect,
                                    const char* label,
                                    bool selected) {
        const float pulse = 0.78f + 0.22f * std::sin(uiPulseTime_ * 4.2f);
        if (selected) {
            SDL_SetRenderDrawColor(renderer, 76, 18, 24, 238);
        } else {
            SDL_SetRenderDrawColor(renderer, 10, 12, 18, 216);
        }
        SDL_RenderFillRect(renderer, &rect);

        SDL_SetRenderDrawColor(renderer,
                               selected ? 236 : 92,
                               selected ? 70 : 48,
                               selected ? 78 : 58,
                               selected ? 255 : 205);
        SDL_RenderRect(renderer, &rect);

        if (selected) {
            const SDL_FRect accent{rect.x + 9.0f * uiScale,
                                   rect.y + 10.0f * uiScale,
                                   4.0f * uiScale,
                                   rect.h - 20.0f * uiScale};
            SDL_SetRenderDrawColor(renderer,
                                   236,
                                   70,
                                   78,
                                   static_cast<Uint8>(255.0f * pulse));
            SDL_RenderFillRect(renderer, &accent);
        }

        const float labelScale = 2.4f * uiScale;
        const float labelH = 8.0f * labelScale;
        drawCenteredText(renderer,
                         rect.x + rect.w * 0.5f,
                         rect.y + (rect.h - labelH) * 0.5f - 2.0f * uiScale,
                         labelScale,
                         selected ? ColorRGBA{255, 238, 240, 255}
                                  : ColorRGBA{198, 204, 216, 230},
                         label);
    };

    drawMenuButton(layout.startButton, "Start", mainMenuSelection_ == 0);
    drawMenuButton(layout.quitButton, "Wyjdz", mainMenuSelection_ == 1);

    drawCenteredText(renderer,
                     winW * 0.5f,
                     layout.quitButton.y + layout.quitButton.h + 22.0f * uiScale,
                     1.3f * uiScale,
                     ColorRGBA{160, 168, 182, 205},
                     "[ W / S ] wybor    [ ENTER ] zatwierdz");

    const std::string credit = "Made By BBO(Bring Back Ondraszek)";
    const float creditScale = 1.3f * uiScale;
    const float creditW = static_cast<float>(credit.size()) *
                          static_cast<float>(SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE) *
                          creditScale;
    drawText(renderer,
             winW - creditW - 24.0f * uiScale,
             winH - 34.0f * uiScale,
             creditScale,
             ColorRGBA{182, 188, 200, 215},
             credit);
}

void UiSystem::renderTitleIntro(SDL_Renderer* renderer, int viewW, int viewH) {
    const float winW = static_cast<float>(viewW);
    const float winH = static_cast<float>(viewH);

    const SDL_FRect full{0.0f, 0.0f, winW, winH};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 4, 5, 9, 240);
    SDL_RenderFillRect(renderer, &full);

    const float uiScale = std::clamp(std::min(winW / 1280.0f, winH / 720.0f), 0.75f, 1.15f);
    const SDL_FRect card = computeCompactModalRect(viewW, viewH, 880.0f * uiScale, 580.0f * uiScale);
    const float centerX = card.x + card.w * 0.5f;
    const float padX = 44.0f * uiScale;
    const float innerW = card.w - padX * 2.0f;

    SDL_SetRenderDrawColor(renderer, 12, 14, 20, 252);
    SDL_RenderFillRect(renderer, &card);
    SDL_SetRenderDrawColor(renderer, 168, 52, 62, 255);
    SDL_RenderRect(renderer, &card);

    float cursorY = card.y + 28.0f * uiScale;

    drawCenteredText(renderer,
                     centerX,
                     cursorY,
                     2.4f * uiScale,
                     ColorRGBA{235, 68, 76, 255},
                     "WSZYSTKO MA SWOJA CENE");
    cursorY += 38.0f * uiScale;

    SDL_SetRenderDrawColor(renderer, 96, 42, 48, 200);
    SDL_RenderLine(
        renderer, card.x + padX, cursorY, card.x + card.w - padX, cursorY);
    cursorY += 18.0f * uiScale;

    cursorY = drawWrappedText(
        renderer,
        card.x + padX,
        cursorY,
        innerW,
        22.0f * uiScale,
        1.30f * uiScale,
        ColorRGBA{205, 210, 222, 255},
        "Budzisz sie bez broni w zamknietym skrzydle osrodka badawczego. "
        "Przeszukaj pierwsze pomieszczenia, zbieraj notatki i zlam szyfr do "
        "Zbrojowni, zanim zejdziesz w glab kompleksu.",
        true);

    cursorY += 22.0f * uiScale;
    drawCenteredText(renderer,
                     centerX,
                     cursorY,
                     1.45f * uiScale,
                     ColorRGBA{242, 208, 128, 255},
                     "STEROWANIE (stan postaci i mape sprawdzisz pod [TAB])");
    cursorY += 30.0f * uiScale;

    struct ControlRow {
        const char* keyLabel;
        const char* actionDesc;
    };

    constexpr ControlRow kRows[] = {
        {"[W / A / S / D]", "Ruch postaci po kompleksie"},
        {"[Kursor Myszy]", "Celowanie i kierunek broni"},
        {"[E]", "Interakcja (Podnies / Notatka / Zamek / Skrzynia / Oltarz)"},
        {"[TAB]", "Menu Pauzy: Ekwipunek, EKG, Mapa, Notatnik"},
        {"[LPM]", "Atak bronia (Biala = cicha, Pistolet = glosny strzal)"},
        {"[1 - 6 / Scroll]", "Szybki wybor slotu broni lub uzycie apteczki"},
        {"[R]", "Przeladowanie pistoletu z amunicji w ekwipunku"},
    };

    const float keyColX = card.x + padX + 12.0f * uiScale;
    const float descColX = card.x + padX + 205.0f * uiScale;
    const float descMaxW = std::max(120.0f, (card.x + card.w - padX) - descColX);
    const float rowScale = 1.25f * uiScale;
    const float lineH = 20.0f * uiScale;

    for (const auto& row : kRows) {
        drawText(renderer,
                 keyColX,
                 cursorY,
                 rowScale,
                 ColorRGBA{248, 220, 145, 255},
                 row.keyLabel);
        const float nextY = drawWrappedText(renderer,
                                            descColX,
                                            cursorY,
                                            descMaxW,
                                            lineH,
                                            rowScale,
                                            ColorRGBA{222, 228, 240, 255},
                                            row.actionDesc,
                                            false);
        cursorY = std::max(cursorY + 26.0f * uiScale, nextY + 6.0f * uiScale);
    }

    const float blink = 0.65f + 0.35f * std::sin(uiPulseTime_ * 4.5f);
    const std::uint8_t promptAlpha = static_cast<std::uint8_t>(blink * 255.0f);
    const float promptY = std::max(cursorY + 12.0f * uiScale, card.y + card.h - 42.0f * uiScale);
    drawCenteredText(renderer,
                     centerX,
                     promptY,
                     1.45f * uiScale,
                     ColorRGBA{250, 224, 145, promptAlpha},
                     "[ WCISNIJ ENTER LUB KLIKNIJ, ABY ROZPOCZAC ]");
}

void UiSystem::renderEkgMonitor(SDL_Renderer* renderer,
                                const SDL_FRect& box,
                                const Player& player) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 10, 16, 16, 255);
    SDL_RenderFillRect(renderer, &box);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 28, 52, 48, 120);
    for (float gx = box.x + 24.0f; gx < box.x + box.w; gx += 24.0f) {
        SDL_RenderLine(renderer, gx, box.y, gx, box.y + box.h);
    }
    for (float gy = box.y + 20.0f; gy < box.y + box.h; gy += 20.0f) {
        SDL_RenderLine(renderer, box.x, gy, box.x + box.w, gy);
    }

    const float hpRatio = std::clamp(
        player.senses().health / std::max(1.0f, player.senses().maxHealth), 0.0f, 1.0f);

    ColorRGBA waveCol{58, 224, 112, 255};
    const char* stateLabel = "FINE (DOBRY)";
    float heartRateHz = 1.15f;

    if (hpRatio < 0.30f) {
        waveCol = ColorRGBA{235, 58, 64, 255};
        stateLabel = "DANGER (KRYTYCZNY)";
        heartRateHz = 2.15f;
    } else if (hpRatio < 0.65f) {
        waveCol = ColorRGBA{238, 182, 58, 255};
        stateLabel = "CAUTION (RANNY)";
        heartRateHz = 1.55f;
    }

    constexpr int kSamples = 110;
    std::array<SDL_FPoint, kSamples> pts{};
    const float baselineY = box.y + box.h * 0.56f;
    const float amp = box.h * 0.36f;

    for (int i = 0; i < kSamples; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kSamples - 1);
        const float phase = u * 2.2f - uiPulseTime_ * heartRateHz;
        const float yOffset = evaluateEkgWave(phase) * amp;
        pts[static_cast<std::size_t>(i)] = SDL_FPoint{
            box.x + 8.0f + u * (box.w - 16.0f),
            baselineY - yOffset,
        };
    }

    SDL_SetRenderDrawColor(renderer, waveCol.r, waveCol.g, waveCol.b, 255);
    SDL_RenderLines(renderer, pts.data(), kSamples);

    SDL_SetRenderDrawColor(renderer, 74, 96, 102, 255);
    SDL_RenderRect(renderer, &box);

    drawText(renderer, box.x + 10.0f, box.y + 8.0f, 1.35f, waveCol, stateLabel);

    char hpLabel[64]{};
    std::snprintf(hpLabel,
                  sizeof(hpLabel),
                  "%.0f / %.0f HP",
                  player.senses().health,
                  player.senses().maxHealth);
    drawText(renderer,
             box.x + box.w - 125.0f,
             box.y + box.h - 22.0f,
             1.3f,
             ColorRGBA{210, 220, 230, 255},
             hpLabel);
}

void UiSystem::renderInventoryTab(SDL_Renderer* renderer,
                                  const SDL_FRect& contentRect,
                                  const AssetManager& assets,
                                  const Player& player,
                                  const HexSystem& hexSystem) {
    const SDL_FRect ekgBox{contentRect.x + 16.0f, contentRect.y + 16.0f, 340.0f, 132.0f};
    renderEkgMonitor(renderer, ekgBox, player);

    const Inventory& inv = player.inventory();
    const std::size_t invCapacity = std::max<std::size_t>(1, inv.capacity());
    if (selectedInvSlot_ >= invCapacity) {
        selectedInvSlot_ = invCapacity - 1;
    }
    drawText(renderer,
             contentRect.x + 16.0f,
             contentRect.y + 156.0f,
             1.35f,
             ColorRGBA{195, 205, 222, 255},
             "EKWIPUNEK [" + std::to_string(invCapacity) + " SLOTOW]:");

    constexpr float kCellSize = 86.0f;
    constexpr float kCellGap = 12.0f;
    const float gridX = contentRect.x + 16.0f;
    const float gridY = contentRect.y + 178.0f;

    for (std::size_t i = 0; i < invCapacity; ++i) {
        const std::size_t col = i % 3;
        const std::size_t row = i / 3;
        const SDL_FRect cellRect{
            gridX + static_cast<float>(col) * (kCellSize + kCellGap),
            gridY + static_cast<float>(row) * (kCellSize + kCellGap),
            kCellSize,
            kCellSize,
        };

        const bool isSelected = (selectedInvSlot_ == i);
        const bool isEquipped =
            inv.equippedSlot().has_value() && (*inv.equippedSlot() == i);

        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(
            renderer, isSelected ? 36 : 20, isSelected ? 44 : 24, isSelected ? 58 : 34, 255);
        SDL_RenderFillRect(renderer, &cellRect);

        SDL_SetRenderDrawColor(renderer,
                               isSelected ? 245 : (isEquipped ? 210 : 76),
                               isSelected ? 210 : (isEquipped ? 160 : 86),
                               isSelected ? 95 : (isEquipped ? 60 : 106),
                               255);
        SDL_RenderRect(renderer, &cellRect);

        const auto& slotOpt = inv.slot(i);
        if (slotOpt.has_value()) {
            const SDL_FRect iconRect{
                cellRect.x + 18.0f,
                cellRect.y + 12.0f,
                50.0f,
                50.0f,
            };
            drawItemIcon(renderer, assets, *slotOpt, iconRect);

            if (isEquipped) {
                drawText(renderer,
                         cellRect.x + 6.0f,
                         cellRect.y + 6.0f,
                         1.2f,
                         ColorRGBA{250, 200, 80, 255},
                         "EQ");
            }

            char countStr[24]{};
            if (slotOpt->type == ItemType::MeleeWeapon) {
                std::snprintf(countStr,
                              sizeof(countStr),
                              "DUR %d/%d",
                              slotOpt->durability,
                              slotOpt->maxDurability);
            } else if (slotOpt->type == ItemType::Pistol) {
                std::snprintf(countStr,
                              sizeof(countStr),
                              "%d/%d",
                              slotOpt->ammo,
                              slotOpt->maxAmmo);
            } else if (slotOpt->type == ItemType::PistolAmmo) {
                std::snprintf(countStr, sizeof(countStr), "x%d", slotOpt->quantity);
            } else if (slotOpt->type == ItemType::Medkit) {
                std::snprintf(countStr, sizeof(countStr), "+45 HP");
            } else if (slotOpt->type == ItemType::Key) {
                std::snprintf(countStr, sizeof(countStr), "KLUCZ");
            }
            drawText(renderer,
                     cellRect.x + 6.0f,
                     cellRect.y + 66.0f,
                     1.2f,
                     ColorRGBA{225, 230, 240, 255},
                     countStr);
        }
    }

    const float btnY = gridY + 2.0f * (kCellSize + kCellGap) + 8.0f;
    const SDL_FRect useBtn{gridX, btnY, 136.0f, 36.0f};
    const SDL_FRect examBtn{gridX + 146.0f, btnY, 92.0f, 36.0f};
    const SDL_FRect dropBtn{gridX + 248.0f, btnY, 92.0f, 36.0f};

    auto drawBtn = [&](const SDL_FRect& r, const char* label, ColorRGBA border) {
        SDL_SetRenderDrawColor(renderer, 28, 34, 46, 255);
        SDL_RenderFillRect(renderer, &r);
        SDL_SetRenderDrawColor(renderer, border.r, border.g, border.b, 255);
        SDL_RenderRect(renderer, &r);
        drawText(
            renderer, r.x + 10.0f, r.y + 11.0f, 1.25f, ColorRGBA{235, 238, 245, 255}, label);
    };

    drawBtn(useBtn, "UZYJ/WYPOSAZ", ColorRGBA{95, 180, 120, 255});
    drawBtn(examBtn, "ZBADAJ", ColorRGBA{110, 155, 215, 255});
    drawBtn(dropBtn, "WYRZUC", ColorRGBA{195, 85, 85, 255});

    const SDL_FRect inspectBox{
        contentRect.x + 16.0f,
        btnY + 48.0f,
        contentRect.w - 32.0f,
        contentRect.h - (btnY - contentRect.y + 58.0f),
    };
    if (inspectBox.h >= 40.0f) {
        SDL_SetRenderDrawColor(renderer, 14, 18, 26, 255);
        SDL_RenderFillRect(renderer, &inspectBox);
        SDL_SetRenderDrawColor(renderer, 64, 74, 92, 255);
        SDL_RenderRect(renderer, &inspectBox);

        const std::string info = examineText_.empty()
                                     ? "Wybierz slot i kliknij [ZBADAJ], aby obejrzec przedmiot."
                                     : examineText_;
        drawWrappedText(renderer,
                        inspectBox.x + 12.0f,
                        inspectBox.y + 10.0f,
                        inspectBox.w - 24.0f,
                        20.0f,
                        1.3f,
                        ColorRGBA{215, 222, 235, 255},
                        info);
    }

    const float rightX = contentRect.x + 388.0f;
    const float rightW = contentRect.w - 404.0f;
    const SDL_FRect rightBox{
        rightX,
        contentRect.y + 16.0f,
        rightW,
        btnY + 36.0f - (contentRect.y + 16.0f),
    };

    SDL_SetRenderDrawColor(renderer, 16, 20, 28, 255);
    SDL_RenderFillRect(renderer, &rightBox);
    SDL_SetRenderDrawColor(renderer, 74, 82, 102, 255);
    SDL_RenderRect(renderer, &rightBox);

    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 12.0f,
             1.45f,
             ColorRGBA{240, 205, 120, 255},
             "4 ZMYSLY GRACZA:");

    const PlayerSenses& s = player.senses();
    auto senseColor = [](float cur, float base) {
        if (cur > base + 0.5f) {
            return ColorRGBA{85, 220, 125, 255};
        }
        if (cur < base - 0.5f) {
            return ColorRGBA{235, 85, 85, 255};
        }
        return ColorRGBA{215, 222, 235, 255};
    };

    char buf[128]{};
    const float fovPercent =
        s.visionHalfAngleRad / PlayerSenses::kBaseVisionHalfAngleRad * 100.0f;
    const char* coneSide = "";
    if (s.visionConeCenterRad > 0.001f) {
        coneSide = " (prawa)";
    } else if (s.visionConeCenterRad < -0.001f) {
        coneSide = " (lewa)";
    }
    const char* lightSuffix =
        s.flashlightDisabled ? " [ECHOLOKACJA PASYWNA]" : "";
    std::snprintf(buf,
                  sizeof(buf),
                  "1. Widzenie: %.0f px  snop %.0f%%%s%s",
                  s.visionRange,
                  fovPercent,
                  coneSide,
                  lightSuffix);
    ColorRGBA visionColor{215, 222, 235, 255};
    if (s.visionRange < PlayerSenses::kBaseVisionRange - 0.5f ||
        s.visionHalfAngleRad < PlayerSenses::kBaseVisionHalfAngleRad - 0.001f) {
        visionColor = ColorRGBA{235, 85, 85, 255};
    } else if (s.visionRange > PlayerSenses::kBaseVisionRange + 0.5f ||
               s.visionHalfAngleRad > PlayerSenses::kBaseVisionHalfAngleRad + 0.001f) {
        visionColor = ColorRGBA{85, 220, 125, 255};
    }
    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 42.0f,
             1.3f,
             visionColor,
             buf);

    std::snprintf(buf, sizeof(buf), "2. Predkosc Chodu:     %.0f px/s", s.moveSpeed);
    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 66.0f,
             1.3f,
             senseColor(s.moveSpeed, PlayerSenses::kBaseMoveSpeed),
             buf);

    std::snprintf(buf, sizeof(buf), "3. Zdrowie Maks.:      %.0f HP", s.maxHealth);
    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 90.0f,
             1.3f,
             senseColor(s.maxHealth, PlayerSenses::kBaseMaxHealth),
             buf);

    const char* sixthSuffix = s.sixthSenseDisabled
                                  ? " [ZANIK!]"
                                  : (s.sixthSenseHallucinations ? " [FALSYWE PULSY!]" : "");
    std::snprintf(
        buf, sizeof(buf), "4. Szosty Zmysl:       %.0f px%s", s.sixthSenseRange, sixthSuffix);
    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 114.0f,
             1.3f,
             (s.sixthSenseDisabled || s.sixthSenseHallucinations)
                 ? ColorRGBA{235, 85, 95, 255}
                 : senseColor(s.sixthSenseRange, PlayerSenses::kBaseSixthSenseRange),
             buf);

    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 140.0f,
             1.35f,
             ColorRGBA{228, 105, 115, 255},
             "AKTYWNE HEXY (PAKTY):");

    if (hexSystem.activeHexIds().empty()) {
        drawText(renderer,
                 rightX + 16.0f,
                 rightBox.y + 166.0f,
                 1.25f,
                 ColorRGBA{145, 155, 175, 255},
                 "Brak zawartych paktow.");
    } else {
        // Compact three-line blocks (name / Dar / Cena) so all seven pacts fit
        // inside the character sheet without spilling over the status panel.
        const float textWidth = rightW - 30.0f;
        float hy = rightBox.y + 163.0f;
        for (const auto& id : hexSystem.activeHexIds()) {
            const HexDeal* deal = hexSystem.findDeal(id);
            if (deal == nullptr) {
                continue;
            }
            drawText(renderer,
                     rightX + 16.0f,
                     hy,
                     1.12f,
                     ColorRGBA{245, 215, 130, 255},
                     elideDebugText("* " + deal->name, textWidth, 1.12f));
            drawText(renderer,
                     rightX + 24.0f,
                     hy + 12.0f,
                     0.95f,
                     ColorRGBA{105, 215, 135, 255},
                     elideDebugText("+ " + deal->boonDescription, textWidth, 0.95f));
            drawText(renderer,
                     rightX + 24.0f,
                     hy + 23.0f,
                     0.95f,
                     ColorRGBA{235, 95, 95, 255},
                     elideDebugText("- " + deal->priceDescription, textWidth, 0.95f));
            hy += 33.0f;
        }
    }
}

void UiSystem::renderMapTab(SDL_Renderer* renderer,
                            const SDL_FRect& contentRect,
                            const Player& player,
                            const Room& worldMap) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 10, 14, 20, 255);
    SDL_RenderFillRect(renderer, &contentRect);
    SDL_SetRenderDrawColor(renderer, 58, 72, 94, 255);
    SDL_RenderRect(renderer, &contentRect);

    drawText(renderer,
             contentRect.x + 20.0f,
             contentRect.y + 14.0f,
             1.5f,
             ColorRGBA{225, 232, 245, 255},
             "SCHEMAT KOMPLEKSU (ODKRYTE SEKTORY)");

    const float availW = contentRect.w - 64.0f;
    const float availH = contentRect.h - 92.0f;
    const float mapTileW = static_cast<float>(std::max(1, worldMap.width()));
    const float mapTileH = static_cast<float>(std::max(1, worldMap.height()));
    const float tilePx = std::min(availW / mapTileW, availH / mapTileH);

    const float mapDrawW = mapTileW * tilePx;
    const float mapDrawH = mapTileH * tilePx;
    const float originX = contentRect.x + (contentRect.w - mapDrawW) * 0.5f;
    const float originY = contentRect.y + 46.0f + (availH - mapDrawH) * 0.5f;

    // 1. Draw discovered RoomZones in their true continuous-map geometry
    for (const auto& zone : worldMap.zones()) {
        const RoomMapStatus status = worldMap.zoneStatus(zone);
        if (status == RoomMapStatus::Undiscovered) {
            continue;
        }

        const SDL_FRect box{
            originX + static_cast<float>(zone.tileX) * tilePx,
            originY + static_cast<float>(zone.tileY) * tilePx,
            static_cast<float>(zone.tileW) * tilePx,
            static_cast<float>(zone.tileH) * tilePx,
        };

        const ColorRGBA fillCol = (status == RoomMapStatus::Cleared)
                                      ? ColorRGBA{34, 88, 158, 255}
                                      : ColorRGBA{154, 38, 46, 255};
        const ColorRGBA borderCol = (status == RoomMapStatus::Cleared)
                                        ? ColorRGBA{102, 182, 250, 255}
                                        : ColorRGBA{242, 92, 98, 255};

        SDL_SetRenderDrawColor(renderer, fillCol.r, fillCol.g, fillCol.b, 255);
        SDL_RenderFillRect(renderer, &box);
        SDL_SetRenderDrawColor(renderer, borderCol.r, borderCol.g, borderCol.b, 255);
        SDL_RenderRect(renderer, &box);

        drawText(renderer,
                 box.x + 6.0f,
                 box.y + 6.0f,
                 1.15f,
                 ColorRGBA{245, 246, 250, 255},
                 zone.name);

        if (zone.isSafeRoom) {
            const SDL_FRect badge{box.x + 6.0f, box.y + 24.0f, 48.0f, 20.0f};
            SDL_SetRenderDrawColor(renderer, 42, 130, 84, 255);
            SDL_RenderFillRect(renderer, &badge);
            SDL_SetRenderDrawColor(renderer, 245, 215, 110, 255);
            SDL_RenderRect(renderer, &badge);
            drawText(renderer,
                     badge.x + 5.0f,
                     badge.y + 4.0f,
                     1.1f,
                     ColorRGBA{255, 238, 150, 255},
                     "SAFE");
        }
    }

    // 2. Draw doorways adjacent to any discovered zone
    for (const auto& door : worldMap.doors()) {
        bool touchesVisited = false;
        const Vec2 doorWorld = worldMap.tileCenterWorld(door.tileX, door.tileY);
        for (const auto& zone : worldMap.zones()) {
            if (!zone.visited) {
                continue;
            }
            AABB expanded = zone.worldBounds(Room::kTileSize);
            expanded.x -= Room::kTileSize;
            expanded.y -= Room::kTileSize;
            expanded.w += Room::kTileSize * 2.0f;
            expanded.h += Room::kTileSize * 2.0f;
            if (expanded.containsPoint(doorWorld)) {
                touchesVisited = true;
                break;
            }
        }
        if (!touchesVisited) {
            continue;
        }

        const SDL_FRect dRect{
            originX + static_cast<float>(door.tileX) * tilePx - 1.0f,
            originY + static_cast<float>(door.tileY) * tilePx - 1.0f,
            tilePx + 2.0f,
            tilePx + 2.0f,
        };
        if (door.open) {
            SDL_SetRenderDrawColor(renderer, 125, 228, 158, 255);
        } else if (door.lockType == DoorLockType::CodePuzzle) {
            SDL_SetRenderDrawColor(renderer, 245, 192, 65, 255);
        } else {
            SDL_SetRenderDrawColor(renderer, 245, 72, 78, 255);
        }
        SDL_RenderFillRect(renderer, &dRect);
    }

    // 3. Player live position marker on the continuous world map
    const float px = originX + (player.position().x / Room::kTileSize) * tilePx;
    const float py = originY + (player.position().y / Room::kTileSize) * tilePx;
    const float pulse = 4.5f + std::sin(uiPulseTime_ * 6.0f) * 1.6f;
    const SDL_FRect pMarker{px - pulse, py - pulse, pulse * 2.0f, pulse * 2.0f};
    SDL_SetRenderDrawColor(renderer, 255, 248, 165, 255);
    SDL_RenderFillRect(renderer, &pMarker);

    const float legY = contentRect.y + contentRect.h - 28.0f;
    drawText(renderer,
             contentRect.x + 18.0f,
             legY,
             1.2f,
             ColorRGBA{242, 100, 105, 255},
             "[CZERWONY] VISITED (itemy/zagadki/wrogowie)");
    drawText(renderer,
             contentRect.x + 410.0f,
             legY,
             1.2f,
             ColorRGBA{105, 185, 250, 255},
             "[NIEBIESKI] CLEARED");
    drawText(renderer,
             contentRect.x + 625.0f,
             legY,
             1.2f,
             ColorRGBA{255, 235, 145, 255},
             "[SAFE] Safe Room  [ZOLTY PUNKT] Gracz");
}

void UiSystem::renderNotebookTab(SDL_Renderer* renderer,
                                 const SDL_FRect& contentRect,
                                 Notebook& notebook) {
    const SDL_FRect leftPane{
        contentRect.x + 12.0f,
        contentRect.y + 12.0f,
        420.0f,
        contentRect.h - 24.0f,
    };
    const SDL_FRect rightPane{
        contentRect.x + 444.0f,
        contentRect.y + 12.0f,
        contentRect.w - 456.0f,
        contentRect.h - 24.0f,
    };

    SDL_SetRenderDrawColor(renderer, 14, 18, 26, 255);
    SDL_RenderFillRect(renderer, &leftPane);
    SDL_SetRenderDrawColor(renderer, 64, 76, 96, 255);
    SDL_RenderRect(renderer, &leftPane);

    SDL_SetRenderDrawColor(renderer, 22, 20, 18, 255);
    SDL_RenderFillRect(renderer, &rightPane);
    SDL_SetRenderDrawColor(renderer, 98, 86, 68, 255);
    SDL_RenderRect(renderer, &rightPane);

    char header[64]{};
    std::snprintf(header,
                  sizeof(header),
                  "ZEBRANE DOKUMENTY (%zu / %zu)",
                  notebook.collectedIds().size(),
                  notebook.totalCatalogCount());
    drawText(renderer,
             leftPane.x + 12.0f,
             leftPane.y + 12.0f,
             1.35f,
             ColorRGBA{230, 210, 150, 255},
             header);

    const auto& ids = notebook.collectedIds();
    if (ids.empty()) {
        drawWrappedText(renderer,
                        rightPane.x + 24.0f,
                        rightPane.y + 28.0f,
                        rightPane.w - 48.0f,
                        22.0f,
                        1.4f,
                        ColorRGBA{165, 160, 150, 255},
                        "Nie zebrano jeszcze zadnych notatek.\n\n"
                        "Baduj pomieszczenia latarka lub pasywna echolokacja i podnoś jasne strony klawiszem [E].");
        return;
    }

    if (selectedNoteIndex_ >= ids.size()) {
        selectedNoteIndex_ = 0;
    }

    // Wybrana notatka jest wlasnie wyswietlana w prawym panelu - oznacz ja jako przeczytana.
    if (const NoteEntry* selected = notebook.findNote(ids[selectedNoteIndex_]);
        selected != nullptr) {
        notebook.markRead(selected->id);
    }

    const float listStartY = leftPane.y + 44.0f;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const NoteEntry* entry = notebook.findNote(ids[i]);
        if (entry == nullptr) {
            continue;
        }

        const bool sel = (i == selectedNoteIndex_);
        const bool read = notebook.isRead(entry->id);
        const SDL_FRect rowRect{
            leftPane.x + 8.0f,
            listStartY + static_cast<float>(i) * 46.0f,
            leftPane.w - 16.0f,
            40.0f,
        };
        SDL_SetRenderDrawColor(
            renderer, sel ? 48 : 22, sel ? 42 : 26, sel ? 28 : 36, 255);
        SDL_RenderFillRect(renderer, &rowRect);
        SDL_SetRenderDrawColor(
            renderer, sel ? 235 : 68, sel ? 195 : 78, sel ? 95 : 96, 255);
        SDL_RenderRect(renderer, &rowRect);

        char rowLabel[192]{};
        std::snprintf(rowLabel,
                      sizeof(rowLabel),
                      "%zu. %s",
                      i + 1,
                      entry->title.c_str());
        const ColorRGBA titleColor =
            sel ? ColorRGBA{250, 232, 165, 255}
                : (read ? ColorRGBA{150, 158, 172, 255}
                        : ColorRGBA{228, 214, 170, 255});
        const std::string rowText =
            elideDebugText(rowLabel, rowRect.w - 30.0f, 1.2f);
        drawText(renderer,
                 rowRect.x + 10.0f,
                 rowRect.y + 12.0f,
                 1.2f,
                 titleColor,
                 rowText);

        if (!read) {
            const SDL_FRect unreadMarker{
                rowRect.x + rowRect.w - 18.0f,
                rowRect.y + (rowRect.h - 8.0f) * 0.5f,
                8.0f,
                8.0f,
            };
            SDL_SetRenderDrawColor(renderer, 235, 180, 70, 255);
            SDL_RenderFillRect(renderer, &unreadMarker);
        }
    }

    if (const NoteEntry* activeNote = notebook.findNote(ids[selectedNoteIndex_]);
        activeNote != nullptr) {
        char noteHeader[256]{};
        std::snprintf(noteHeader,
                      sizeof(noteHeader),
                      "%zu / %zu  -  %s",
                      selectedNoteIndex_ + 1,
                      ids.size(),
                      activeNote->title.c_str());
        const std::string headerText =
            elideDebugText(noteHeader, rightPane.w - 48.0f, 1.75f);
        drawText(renderer,
                 rightPane.x + 24.0f,
                 rightPane.y + 22.0f,
                 1.75f,
                 ColorRGBA{244, 222, 162, 255},
                 headerText);

        SDL_SetRenderDrawColor(renderer, 120, 102, 74, 255);
        SDL_RenderLine(renderer,
                       rightPane.x + 24.0f,
                       rightPane.y + 52.0f,
                       rightPane.x + rightPane.w - 24.0f,
                       rightPane.y + 52.0f);

        drawWrappedText(renderer,
                        rightPane.x + 24.0f,
                        rightPane.y + 68.0f,
                        rightPane.w - 48.0f,
                        24.0f,
                        1.4f,
                        ColorRGBA{228, 222, 208, 255},
                        activeNote->content);
    }
}

void UiSystem::renderControlsTab(SDL_Renderer* renderer, const SDL_FRect& contentRect) {
    SDL_SetRenderDrawColor(renderer, 14, 18, 26, 255);
    SDL_RenderFillRect(renderer, &contentRect);
    SDL_SetRenderDrawColor(renderer, 64, 76, 96, 255);
    SDL_RenderRect(renderer, &contentRect);

    float y = contentRect.y + 24.0f;
    const float keyX = contentRect.x + 32.0f;
    const float descX = contentRect.x + 245.0f;
    const float descW = std::max(140.0f, (contentRect.x + contentRect.w - 32.0f) - descX);

    drawText(renderer,
             keyX,
             y,
             1.6f,
             ColorRGBA{242, 208, 128, 255},
             "STEROWANIE I ZASADY PRZETRWANIA");
    y += 44.0f;

    struct Row {
        const char* k;
        const char* d;
    };
    constexpr Row kRows[] = {
        {"[W / A / S / D]", "Poruszanie sie postacia po kompleksie"},
        {"[Mysz]", "Celowanie i kierunek broni"},
        {"[E]", "Interakcja z przedmiotami, notatkami, plakatami, zamkami i oltarzami"},
        {"[LPM]", "Atak wyekwipowana bronia"},
        {"[1 - 6 / Scroll]", "Szybka zmiana broni lub uzycie apteczki"},
        {"[R]", "Przeladowanie pistoletu z zapasowej amunicji"},
        {"[TAB] / [Q, E]", "Menu i przelaczanie zakladek"},
    };

    for (const auto& r : kRows) {
        drawText(renderer, keyX, y, 1.3f, ColorRGBA{248, 220, 145, 255}, r.k);
        const float nextY = drawWrappedText(
            renderer, descX, y, descW, 20.0f, 1.3f, ColorRGBA{220, 228, 240, 255}, r.d);
        y = std::max(y + 28.0f, nextY + 6.0f);
    }

    y += 18.0f;
    (void)drawWrappedText(
        renderer,
        keyX,
        y,
        contentRect.w - 64.0f,
        22.0f,
        1.25f,
        ColorRGBA{225, 165, 165, 255},
        "WSKAZOWKA: Szosty Zmysl objawia ukrytych w ciemnosci wrogow jako pulsujace "
        "czerwone okregi. Kazdy Oltarz Hexow oferuje jeden unikalny "
        "pakt - raz uzyty oltarz gasnie na zawsze.");
}

void UiSystem::renderPauseMenu(SDL_Renderer* renderer,
                               int viewW,
                               int viewH,
                               const AssetManager& assets,
                               const Player& player,
                               const Room& worldMap,
                               const HexSystem& hexSystem,
                               Notebook& notebook) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 12, 15, 22, 245);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 96, 110, 136, 255);
    SDL_RenderRect(renderer, &panel);

    constexpr const char* kTabNames[4] = {
        "1. EKWIPUNEK",
        "2. MAPA",
        "3. NOTATNIK",
        "4. STEROWANIE",
    };
    const float tabW = 178.0f;
    for (int t = 0; t < 4; ++t) {
        const bool active = (static_cast<int>(activeTab_) == t);
        const SDL_FRect tabRect{
            panel.x + 20.0f + static_cast<float>(t) * (tabW + 10.0f),
            panel.y + 12.0f,
            tabW,
            38.0f,
        };
        SDL_SetRenderDrawColor(
            renderer, active ? 44 : 20, active ? 52 : 24, active ? 68 : 34, 255);
        SDL_RenderFillRect(renderer, &tabRect);
        SDL_SetRenderDrawColor(
            renderer, active ? 245 : 74, active ? 202 : 84, active ? 95 : 104, 255);
        SDL_RenderRect(renderer, &tabRect);

        drawText(renderer,
                 tabRect.x + 14.0f,
                 tabRect.y + 12.0f,
                 1.3f,
                 active ? ColorRGBA{250, 225, 140, 255} : ColorRGBA{175, 185, 205, 255},
                 kTabNames[t]);
    }

    drawText(renderer,
             panel.x + 782.0f,
             panel.y + 22.0f,
             1.2f,
             ColorRGBA{160, 172, 192, 255},
             "[Q/E] Zakladka");

    const SDL_FRect closeBtn{panel.x + panel.w - 118.0f, panel.y + 12.0f, 104.0f, 34.0f};
    SDL_SetRenderDrawColor(renderer, 48, 24, 28, 255);
    SDL_RenderFillRect(renderer, &closeBtn);
    SDL_SetRenderDrawColor(renderer, 185, 80, 85, 255);
    SDL_RenderRect(renderer, &closeBtn);
    drawText(renderer,
             closeBtn.x + 12.0f,
             closeBtn.y + 10.0f,
             1.25f,
             ColorRGBA{240, 220, 220, 255},
             "ZAMKNIJ");

    const SDL_FRect contentRect{
        panel.x + 20.0f,
        panel.y + 62.0f,
        panel.w - 40.0f,
        panel.h - 82.0f,
    };

    switch (activeTab_) {
        case MenuTab::Inventory:
            renderInventoryTab(renderer, contentRect, assets, player, hexSystem);
            break;
        case MenuTab::Map:
            renderMapTab(renderer, contentRect, player, worldMap);
            break;
        case MenuTab::Notebook:
            renderNotebookTab(renderer, contentRect, notebook);
            break;
        case MenuTab::Controls:
            renderControlsTab(renderer, contentRect);
            break;
    }

    if (!modalFeedback_.empty()) {
        drawText(renderer,
                 panel.x + 24.0f,
                 panel.y + panel.h - 18.0f,
                 1.25f,
                 ColorRGBA{245, 220, 130, 255},
                 modalFeedback_);
    }
}

void UiSystem::renderChestModal(SDL_Renderer* renderer,
                                int viewW,
                                int viewH,
                                const AssetManager& assets,
                                const Player& player) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 14, 16, 22, 245);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 168, 134, 78, 255);
    SDL_RenderRect(renderer, &panel);

    drawText(renderer,
             panel.x + 32.0f,
             panel.y + 20.0f,
             1.8f,
             ColorRGBA{242, 206, 132, 255},
             "SKRZYNIA DEPOZYTOWA (SAFE ROOM)");

    const SDL_FRect closeBtn{panel.x + panel.w - 130.0f, panel.y + 14.0f, 114.0f, 34.0f};
    SDL_SetRenderDrawColor(renderer, 48, 24, 28, 255);
    SDL_RenderFillRect(renderer, &closeBtn);
    SDL_SetRenderDrawColor(renderer, 195, 85, 85, 255);
    SDL_RenderRect(renderer, &closeBtn);
    drawText(renderer,
             closeBtn.x + 12.0f,
             closeBtn.y + 10.0f,
             1.25f,
             ColorRGBA{240, 225, 225, 255},
             "ZAMKNIJ");

    constexpr float kCell = 82.0f;
    constexpr float kGap = 12.0f;
    const float invX = panel.x + 42.0f;
    const float invY = panel.y + 132.0f;

    const Inventory& inv = player.inventory();
    drawText(renderer,
             invX,
             invY - 28.0f,
             1.4f,
             ColorRGBA{205, 215, 230, 255},
             "TWOJ EKWIPUNEK [" + std::to_string(inv.capacity()) +
                 "] (Kliknij -> Schowaj):");

    for (std::size_t i = 0; i < inv.capacity(); ++i) {
        const SDL_FRect r{
            invX + static_cast<float>(i % 3) * (kCell + kGap),
            invY + static_cast<float>(i / 3) * (kCell + kGap),
            kCell,
            kCell,
        };
        SDL_SetRenderDrawColor(renderer, 22, 26, 36, 255);
        SDL_RenderFillRect(renderer, &r);
        SDL_SetRenderDrawColor(renderer, 86, 98, 120, 255);
        SDL_RenderRect(renderer, &r);

        if (const auto& slotOpt = inv.slot(i); slotOpt.has_value()) {
            const SDL_FRect icon{r.x + 16.0f, r.y + 10.0f, 50.0f, 50.0f};
            drawItemIcon(renderer, assets, *slotOpt, icon);
            drawText(renderer,
                     r.x + 6.0f,
                     r.y + 62.0f,
                     1.1f,
                     ColorRGBA{225, 230, 240, 255},
                     slotOpt->name.substr(0, 9));
        }
    }

    const float chestX = panel.x + panel.w - 42.0f - (4.0f * kCell + 3.0f * kGap);
    const float chestY = panel.y + 132.0f;

    drawText(renderer,
             chestX,
             chestY - 28.0f,
             1.4f,
             ColorRGBA{240, 205, 130, 255},
             "ZAWARTOSC SKRZYNI [12] (Kliknij -> Wyjmij):");

    for (std::size_t j = 0; j < kChestCapacity; ++j) {
        const SDL_FRect r{
            chestX + static_cast<float>(j % 4) * (kCell + kGap),
            chestY + static_cast<float>(j / 4) * (kCell + kGap),
            kCell,
            kCell,
        };
        SDL_SetRenderDrawColor(renderer, 26, 22, 18, 255);
        SDL_RenderFillRect(renderer, &r);
        SDL_SetRenderDrawColor(renderer, 128, 102, 68, 255);
        SDL_RenderRect(renderer, &r);

        if (chestSlots_[j].has_value()) {
            const SDL_FRect icon{r.x + 16.0f, r.y + 10.0f, 50.0f, 50.0f};
            drawItemIcon(renderer, assets, *chestSlots_[j], icon);
            drawText(renderer,
                     r.x + 6.0f,
                     r.y + 62.0f,
                     1.1f,
                     ColorRGBA{240, 225, 195, 255},
                     chestSlots_[j]->name.substr(0, 9));
        }
    }

    drawText(renderer,
             panel.x + 42.0f,
             panel.y + panel.h - 42.0f,
             1.35f,
             ColorRGBA{235, 220, 150, 255},
             modalFeedback_);
}

void UiSystem::renderHexAltarModal(SDL_Renderer* renderer,
                                   int viewW,
                                   int viewH,
                                   const HexSystem& hexSystem) {
    const SDL_FRect panel = computeCompactModalRect(viewW, viewH, 740.0f, 380.0f);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 18, 9, 14, 248);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 196, 54, 72, 255);
    SDL_RenderRect(renderer, &panel);

    drawText(renderer,
             panel.x + 32.0f,
             panel.y + 24.0f,
             1.85f,
             ColorRGBA{242, 86, 102, 255},
             "OLTARZ HEXU");

    const HexDeal* deal = activeAltar_ != nullptr
                              ? hexSystem.findDeal(activeAltar_->linkedHexId)
                              : nullptr;

    if (deal != nullptr) {
        drawText(renderer,
                 panel.x + 32.0f,
                 panel.y + 78.0f,
                 1.75f,
                 ColorRGBA{248, 222, 145, 255},
                 deal->name);

        drawWrappedText(renderer,
                        panel.x + 32.0f,
                        panel.y + 126.0f,
                        panel.w - 64.0f,
                        24.0f,
                        1.4f,
                        ColorRGBA{98, 228, 138, 255},
                        "OTRZYMASZ NA STALE:  " + deal->boonDescription);

        drawWrappedText(renderer,
                        panel.x + 32.0f,
                        panel.y + 188.0f,
                        panel.w - 64.0f,
                        24.0f,
                        1.4f,
                        ColorRGBA{245, 88, 94, 255},
                        "ZAPLACISZ ZMYSLAMI:  " + deal->priceDescription);

        drawText(renderer,
                 panel.x + 32.0f,
                 panel.y + 252.0f,
                 1.25f,
                 ColorRGBA{185, 175, 182, 255},
                 "Po zlozeniu przysiegi ten oltarz zgasnie bezpowrotnie.");
    } else {
        drawText(renderer,
                 panel.x + 32.0f,
                 panel.y + 130.0f,
                 1.4f,
                 ColorRGBA{200, 180, 180, 255},
                 "Oltarz milczy.");
    }

    const SDL_FRect acceptBtn{panel.x + 110.0f, panel.y + panel.h - 76.0f, 230.0f, 46.0f};
    const SDL_FRect leaveBtn{
        panel.x + panel.w - 340.0f, panel.y + panel.h - 76.0f, 230.0f, 46.0f};

    SDL_SetRenderDrawColor(renderer, 98, 22, 34, 255);
    SDL_RenderFillRect(renderer, &acceptBtn);
    SDL_SetRenderDrawColor(renderer, 242, 95, 108, 255);
    SDL_RenderRect(renderer, &acceptBtn);
    drawText(renderer,
             acceptBtn.x + 24.0f,
             acceptBtn.y + 15.0f,
             1.35f,
             ColorRGBA{255, 235, 230, 255},
             "PRZYJMIJ PAKT");

    SDL_SetRenderDrawColor(renderer, 34, 36, 46, 255);
    SDL_RenderFillRect(renderer, &leaveBtn);
    SDL_SetRenderDrawColor(renderer, 128, 138, 158, 255);
    SDL_RenderRect(renderer, &leaveBtn);
    drawText(renderer,
             leaveBtn.x + 72.0f,
             leaveBtn.y + 15.0f,
             1.35f,
             ColorRGBA{225, 230, 240, 255},
             "ODEJDZ");
}

void UiSystem::renderKeypadModal(SDL_Renderer* renderer, int viewW, int viewH) {
    const SDL_FRect panel = computeCompactModalRect(viewW, viewH, 420.0f, 490.0f);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 14, 18, 24, 248);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 110, 145, 180, 255);
    SDL_RenderRect(renderer, &panel);

    const std::string title = activeKeypad_ != nullptr ? activeKeypad_->puzzleTitle
                                                       : std::string("ZAMEK SZYFROWY");
    drawText(renderer,
             panel.x + 20.0f,
             panel.y + 18.0f,
             1.45f,
             ColorRGBA{225, 235, 248, 255},
             title);

    const SDL_FRect closeBtn{panel.x + panel.w - 106.0f, panel.y + 12.0f, 92.0f, 30.0f};
    SDL_SetRenderDrawColor(renderer, 48, 24, 28, 255);
    SDL_RenderFillRect(renderer, &closeBtn);
    SDL_SetRenderDrawColor(renderer, 190, 80, 85, 255);
    SDL_RenderRect(renderer, &closeBtn);
    drawText(renderer,
             closeBtn.x + 12.0f,
             closeBtn.y + 8.0f,
             1.2f,
             ColorRGBA{240, 220, 220, 255},
             "ZAMKNIJ");

    // Digital LED Code Display
    const SDL_FRect screenBox{panel.x + 48.0f, panel.y + 64.0f, panel.w - 96.0f, 68.0f};
    SDL_SetRenderDrawColor(renderer, 8, 22, 16, 255);
    SDL_RenderFillRect(renderer, &screenBox);
    SDL_SetRenderDrawColor(renderer, 64, 168, 112, 255);
    SDL_RenderRect(renderer, &screenBox);

    const std::size_t expectedLen =
        activeKeypad_ != nullptr ? activeKeypad_->passCode.size() : 4;
    std::string displayStr;
    if (activeKeypad_ != nullptr && activeKeypad_->solved) {
        displayStr = "OTWARTE";
    } else {
        for (std::size_t i = 0; i < expectedLen; ++i) {
            if (i > 0) {
                displayStr += "  ";
            }
            displayStr += (i < keypadInput_.size()) ? keypadInput_[i] : '_';
        }
    }

    drawText(renderer,
             screenBox.x + 68.0f,
             screenBox.y + 22.0f,
             2.2f,
             ColorRGBA{95, 245, 145, 255},
             displayStr);

    constexpr const char* kButtons[12] = {
        "1", "2", "3",
        "4", "5", "6",
        "7", "8", "9",
        "CLR", "0", "OK",
    };

    constexpr float kBtnW = 96.0f;
    constexpr float kBtnH = 58.0f;
    constexpr float kGap = 12.0f;
    const float gridW = 3.0f * kBtnW + 2.0f * kGap;
    const float startX = panel.x + (panel.w - gridW) * 0.5f;
    const float startY = panel.y + 158.0f;

    for (int i = 0; i < 12; ++i) {
        const SDL_FRect btn{
            startX + static_cast<float>(i % 3) * (kBtnW + kGap),
            startY + static_cast<float>(i / 3) * (kBtnH + kGap),
            kBtnW,
            kBtnH,
        };
        const ColorRGBA fill = (i == 11)   ? ColorRGBA{28, 72, 46, 255}
                               : (i == 9)  ? ColorRGBA{68, 30, 34, 255}
                                           : ColorRGBA{28, 34, 46, 255};
        SDL_SetRenderDrawColor(renderer, fill.r, fill.g, fill.b, 255);
        SDL_RenderFillRect(renderer, &btn);
        SDL_SetRenderDrawColor(renderer, 95, 110, 136, 255);
        SDL_RenderRect(renderer, &btn);

        const float textOffset = (i == 9 || i == 11) ? 28.0f : 40.0f;
        drawText(renderer,
                 btn.x + textOffset,
                 btn.y + 20.0f,
                 1.65f,
                 ColorRGBA{235, 240, 248, 255},
                 kButtons[i]);
    }

    drawWrappedText(renderer,
                    panel.x + 24.0f,
                    panel.y + panel.h - 54.0f,
                    panel.w - 48.0f,
                    18.0f,
                    1.15f,
                    ColorRGBA{235, 205, 130, 255},
                    modalFeedback_);
}

void UiSystem::renderAlarmChoiceModal(SDL_Renderer* renderer, int viewW, int viewH) {
    const SDL_FRect panel = computeCompactModalRect(viewW, viewH, 700.0f, 350.0f);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 18, 12, 16, 248);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 214, 108, 62, 255);
    SDL_RenderRect(renderer, &panel);

    drawCenteredText(renderer,
                     panel.x + panel.w * 0.5f,
                     panel.y + 26.0f,
                     1.8f,
                     ColorRGBA{245, 178, 72, 255},
                     "TERMINAL SYRENY ALARMOWEJ");

    float cursorY = panel.y + 78.0f;
    cursorY = drawWrappedText(
        renderer,
        panel.x + 36.0f,
        cursorY,
        panel.w - 72.0f,
        24.0f,
        1.35f,
        ColorRGBA{228, 224, 218, 255},
        "Uruchomienie syreny odciagnie i zdezorientuje zwyklych zakazonych na "
        "korytarzach Oddzialu oraz Prosektorium - przejdziesz bez marnowania amunicji.\n\n"
        "OSTRZEZENIE: Ryk syreny dotrze jednak do Krematorium i obudzi gniew "
        "Straznika strzegacego wyjscia.",
        true);
    (void)cursorY;

    const SDL_FRect triggerBtn{panel.x + 56.0f, panel.y + panel.h - 76.0f, 270.0f, 46.0f};
    const SDL_FRect silentBtn{
        panel.x + panel.w - 326.0f, panel.y + panel.h - 76.0f, 270.0f, 46.0f};

    SDL_SetRenderDrawColor(renderer, 112, 28, 32, 255);
    SDL_RenderFillRect(renderer, &triggerBtn);
    SDL_SetRenderDrawColor(renderer, 245, 92, 86, 255);
    SDL_RenderRect(renderer, &triggerBtn);
    drawCenteredText(renderer,
                     triggerBtn.x + triggerBtn.w * 0.5f,
                     triggerBtn.y + 15.0f,
                     1.35f,
                     ColorRGBA{255, 236, 225, 255},
                     "[1] URUCHOM ALARM");

    SDL_SetRenderDrawColor(renderer, 30, 36, 48, 255);
    SDL_RenderFillRect(renderer, &silentBtn);
    SDL_SetRenderDrawColor(renderer, 118, 138, 168, 255);
    SDL_RenderRect(renderer, &silentBtn);
    drawCenteredText(renderer,
                     silentBtn.x + silentBtn.w * 0.5f,
                     silentBtn.y + 15.0f,
                     1.35f,
                     ColorRGBA{225, 232, 244, 255},
                     "[2] ZOSTAW W CISZY");
}

void UiSystem::renderDocumentInspect(SDL_Renderer* renderer, int viewW, int viewH) {
    const SDL_FRect panel = computeCompactModalRect(viewW, viewH, 760.0f, 540.0f);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 20, 18, 15, 248);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 196, 166, 110, 255);
    SDL_RenderRect(renderer, &panel);

    drawText(renderer,
             panel.x + 32.0f,
             panel.y + 22.0f,
             1.2f,
             ColorRGBA{168, 158, 138, 255},
             "ZNALEZISKO - PODGLAD");

    drawWrappedText(renderer,
                    panel.x + 32.0f,
                    panel.y + 48.0f,
                    panel.w - 64.0f,
                    30.0f,
                    1.8f,
                    ColorRGBA{244, 222, 162, 255},
                    inspectTitle_);

    SDL_SetRenderDrawColor(renderer, 120, 102, 74, 255);
    SDL_RenderLine(renderer,
                   panel.x + 32.0f,
                   panel.y + 96.0f,
                   panel.x + panel.w - 32.0f,
                   panel.y + 96.0f);

    (void)drawWrappedText(renderer,
                          panel.x + 32.0f,
                          panel.y + 116.0f,
                          panel.w - 64.0f,
                          24.0f,
                          1.35f,
                          ColorRGBA{228, 222, 208, 255},
                          inspectContent_);

    drawCenteredText(renderer,
                     panel.x + panel.w * 0.5f,
                     panel.y + panel.h - 34.0f,
                     1.25f,
                     ColorRGBA{175, 185, 205, 255},
                     "[E] / [ESC] ZAMKNIJ");
}

void UiSystem::renderEndingScreen(SDL_Renderer* renderer,
                                  int viewW,
                                  int viewH,
                                  const Room& worldMap,
                                  const HexSystem& hexSystem) {
    const float winW = static_cast<float>(viewW);
    const float winH = static_cast<float>(viewH);

    const SDL_FRect full{0.0f, 0.0f, winW, winH};
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 3, 4, 8, 244);
    SDL_RenderFillRect(renderer, &full);

    const float uiScale =
        std::clamp(std::min(winW / 1280.0f, winH / 720.0f), 0.75f, 1.15f);
    const SDL_FRect card =
        computeCompactModalRect(viewW, viewH, 860.0f * uiScale, 540.0f * uiScale);
    const float centerX = card.x + card.w * 0.5f;
    const float padX = 48.0f * uiScale;
    const float innerW = card.w - padX * 2.0f;

    const bool alarm = worldMap.alarmTriggered();
    const auto& activeHexes = hexSystem.activeHexIds();
    const bool goodEnding = (!alarm && activeHexes.size() <= 1);

    const ColorRGBA borderCol =
        goodEnding ? ColorRGBA{72, 190, 128, 255} : ColorRGBA{188, 48, 58, 255};
    const ColorRGBA titleCol =
        goodEnding ? ColorRGBA{88, 232, 152, 255} : ColorRGBA{238, 66, 74, 255};

    SDL_SetRenderDrawColor(renderer, 11, 13, 19, 252);
    SDL_RenderFillRect(renderer, &card);
    SDL_SetRenderDrawColor(renderer, borderCol.r, borderCol.g, borderCol.b, 255);
    SDL_RenderRect(renderer, &card);

    float cursorY = card.y + 30.0f * uiScale;
    drawCenteredText(renderer,
                     centerX,
                     cursorY,
                     2.1f * uiScale,
                     titleCol,
                     goodEnding ? "ZAKONCZENIE 1 - CZYSTA UCIECZKA"
                                : "ZAKONCZENIE 2 - ZBYT WYSOKA CENA");
    cursorY += 38.0f * uiScale;

    SDL_SetRenderDrawColor(renderer, borderCol.r, borderCol.g, borderCol.b, 160);
    SDL_RenderLine(renderer, card.x + padX, cursorY, card.x + card.w - padX, cursorY);
    cursorY += 20.0f * uiScale;

    const std::string storyText =
        goodEnding
            ? "Uciekles z kompleksu Echo-4, zachowujac wlasne zmysly i czlowieczenstwo. "
              "Nie uruchamiajac syreny alarmowej, nie zbudziles koszmaru z glebi osrodka, "
              "a ciemnosc pozostala zamknieta za stalowa sluza."
            : "Fizycznie opusciles mury kompleksu, ale wszystko mialo swoja cene. "
              "Poswiecone w paktach zmysly oraz przebudzony w glebi korytarzy chaos "
              "naznaczyly Twoj umysl na zawsze.";

    cursorY = drawWrappedText(renderer,
                              card.x + padX,
                              cursorY,
                              innerW,
                              23.0f * uiScale,
                              1.32f * uiScale,
                              ColorRGBA{218, 224, 236, 255},
                              storyText,
                              true);

    cursorY += 22.0f * uiScale;
    drawCenteredText(renderer,
                     centerX,
                     cursorY,
                     1.42f * uiScale,
                     ColorRGBA{242, 208, 128, 255},
                     "PODSUMOWANIE DECYZJI");
    cursorY += 28.0f * uiScale;

    const std::string alarmLine =
        alarm ? "Syrena Alarmowa: URUCHOMIONA (rozbudzono gniew Straznika)"
              : "Syrena Alarmowa: CISZA (zachowano ostroznosc)";
    drawCenteredText(renderer,
                     centerX,
                     cursorY,
                     1.3f * uiScale,
                     alarm ? ColorRGBA{240, 96, 98, 255} : ColorRGBA{112, 224, 148, 255},
                     alarmLine);
    cursorY += 30.0f * uiScale;

    char hexHeader[96]{};
    std::snprintf(hexHeader,
                  sizeof(hexHeader),
                  "Zaplacona cena - Aktywne Hexy (%zu):",
                  activeHexes.size());
    drawCenteredText(renderer,
                     centerX,
                     cursorY,
                     1.3f * uiScale,
                     ColorRGBA{225, 195, 195, 255},
                     hexHeader);
    cursorY += 24.0f * uiScale;

    if (activeHexes.empty()) {
        drawCenteredText(renderer,
                         centerX,
                         cursorY,
                         1.22f * uiScale,
                         ColorRGBA{165, 205, 178, 255},
                         "Brak zawartych paktow - ocalono pelnie wszystkich zmyslow.");
    } else {
        for (const auto& hexId : activeHexes) {
            const HexDeal* deal = hexSystem.findDeal(hexId);
            const std::string line =
                deal != nullptr
                    ? ("* " + deal->name + " [" + deal->priceDescription + "]")
                    : ("* " + hexId);
            cursorY = drawWrappedText(renderer,
                                      card.x + padX,
                                      cursorY,
                                      innerW,
                                      20.0f * uiScale,
                                      1.18f * uiScale,
                                      ColorRGBA{235, 128, 132, 255},
                                      line,
                                      true);
            cursorY += 4.0f * uiScale;
        }
    }

    const float btnW = 240.0f * uiScale;
    const float btnH = 44.0f * uiScale;
    const float gap = 28.0f * uiScale;
    const float totalW = 2.0f * btnW + gap;
    const float startX = card.x + (card.w - totalW) * 0.5f;
    const float btnY = card.y + card.h - 68.0f * uiScale;

    const SDL_FRect restartBtn{startX, btnY, btnW, btnH};
    const SDL_FRect quitBtn{startX + btnW + gap, btnY, btnW, btnH};

    SDL_SetRenderDrawColor(renderer, 34, 58, 46, 255);
    SDL_RenderFillRect(renderer, &restartBtn);
    SDL_SetRenderDrawColor(renderer, 102, 212, 146, 255);
    SDL_RenderRect(renderer, &restartBtn);
    drawCenteredText(renderer,
                     restartBtn.x + restartBtn.w * 0.5f,
                     restartBtn.y + 14.0f * uiScale,
                     1.3f * uiScale,
                     ColorRGBA{235, 248, 240, 255},
                     "[R] ZAGRAJ PONOWNIE");

    SDL_SetRenderDrawColor(renderer, 54, 28, 32, 255);
    SDL_RenderFillRect(renderer, &quitBtn);
    SDL_SetRenderDrawColor(renderer, 205, 90, 96, 255);
    SDL_RenderRect(renderer, &quitBtn);
    drawCenteredText(renderer,
                     quitBtn.x + quitBtn.w * 0.5f,
                     quitBtn.y + 14.0f * uiScale,
                     1.3f * uiScale,
                     ColorRGBA{245, 228, 228, 255},
                     "[ESC] WYJSCIE");
}

void UiSystem::render(SDL_Renderer* renderer,
                      const AssetManager& assets,
                      const Player& player,
                      const Room& worldMap,
                      const HexSystem& hexSystem,
                      Notebook& notebook) {
    if (mode_ == UiMode::None || renderer == nullptr) {
        return;
    }

    int viewW = 1280;
    int viewH = 720;
    SDL_GetRenderOutputSize(renderer, &viewW, &viewH);

    if (mode_ == UiMode::MainMenu) {
        renderMainMenu(renderer, viewW, viewH);
        return;
    }
    if (mode_ == UiMode::TitleIntro) {
        renderTitleIntro(renderer, viewW, viewH);
        return;
    }
    if (mode_ == UiMode::EndingScreen) {
        renderEndingScreen(renderer, viewW, viewH, worldMap, hexSystem);
        return;
    }

    const SDL_FRect backdrop{
        0.0f,
        0.0f,
        static_cast<float>(viewW),
        static_cast<float>(viewH),
    };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 2, 3, 6, 185);
    SDL_RenderFillRect(renderer, &backdrop);

    switch (mode_) {
        case UiMode::PauseMenu:
            renderPauseMenu(
                renderer, viewW, viewH, assets, player, worldMap, hexSystem, notebook);
            break;
        case UiMode::ChestStorage:
            renderChestModal(renderer, viewW, viewH, assets, player);
            break;
        case UiMode::HexAltar:
            renderHexAltarModal(renderer, viewW, viewH, hexSystem);
            break;
        case UiMode::KeypadPuzzle:
            renderKeypadModal(renderer, viewW, viewH);
            break;
        case UiMode::AlarmChoice:
            renderAlarmChoiceModal(renderer, viewW, viewH);
            break;
        case UiMode::DocumentInspect:
            renderDocumentInspect(renderer, viewW, viewH);
            break;
        case UiMode::None:
        case UiMode::MainMenu:
        case UiMode::TitleIntro:
        case UiMode::EndingScreen:
            break;
    }
}

} // namespace hackathon
