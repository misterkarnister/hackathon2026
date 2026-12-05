#include "UiSystem.hpp"

#include "AssetManager.hpp"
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
    const float w = std::min(1040.0f, static_cast<float>(viewW) - 64.0f);
    const float h = std::min(620.0f, static_cast<float>(viewH) - 64.0f);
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

// Synthetic P-Q-R-S-T heartbeat waveform on normalized cycle phase [0, 1)
float evaluateEkgWave(float phase) {
    phase = phase - std::floor(phase);
    if (phase > 0.10f && phase < 0.18f) {
        // P wave
        const float t = (phase - 0.14f) / 0.04f;
        return 0.18f * std::exp(-t * t * 2.5f);
    }
    if (phase >= 0.22f && phase < 0.25f) {
        // Q dip
        const float t = (phase - 0.235f) / 0.015f;
        return -0.22f * std::exp(-t * t * 3.0f);
    }
    if (phase >= 0.25f && phase < 0.30f) {
        // Sharp R spike
        const float t = (phase - 0.275f) / 0.016f;
        return 0.95f * std::exp(-t * t * 3.5f);
    }
    if (phase >= 0.30f && phase < 0.34f) {
        // S dip
        const float t = (phase - 0.315f) / 0.015f;
        return -0.34f * std::exp(-t * t * 3.0f);
    }
    if (phase >= 0.42f && phase < 0.56f) {
        // T wave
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
                stats, sizeof(stats), " [Pasuje do zamka: %s]", item.keyId.c_str());
            break;
    }
    return item.name + ": " + item.description + stats;
}

} // namespace

void UiSystem::resetForNewRun() {
    mode_ = UiMode::None;
    activeTab_ = MenuTab::Inventory;
    selectedInvSlot_ = 0;
    selectedNoteIndex_ = 0;
    examineText_.clear();
    modalFeedback_.clear();
    for (auto& slotOpt : chestSlots_) {
        slotOpt.reset();
    }
}

void UiSystem::updateVisuals(float deltaSeconds) {
    uiPulseTime_ += deltaSeconds;
}

void UiSystem::togglePauseMenu() {
    if (mode_ == UiMode::PauseMenu) {
        mode_ = UiMode::None;
    } else {
        mode_ = UiMode::PauseMenu;
        modalFeedback_.clear();
    }
}

void UiSystem::openPauseMenuOnTab(MenuTab tab) {
    mode_ = UiMode::PauseMenu;
    activeTab_ = tab;
    modalFeedback_.clear();
}

void UiSystem::openChestStorage() {
    mode_ = UiMode::ChestStorage;
    modalFeedback_ = "Kliknij przedmiot, aby przeniesc miedzy Ekwipunkiem a Skrzynia.";
}

void UiSystem::openHexAltar() {
    mode_ = UiMode::HexAltar;
    modalFeedback_ = "Kazdy pakt jest nieodwracalny. Wybierz madrze.";
}

void UiSystem::closeAll() {
    mode_ = UiMode::None;
    modalFeedback_.clear();
}

void UiSystem::cycleTab(int direction) {
    const int current = static_cast<int>(activeTab_);
    const int next = (current + direction + 3) % 3;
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

void UiSystem::handleEvent(const SDL_Event& event,
                           SDL_Renderer* renderer,
                           Player& player,
                           Room& currentRoom,
                           HexSystem& hexSystem,
                           const Notebook& notebook,
                           std::string& outFeedback) {
    if (mode_ == UiMode::None) {
        return;
    }

    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        const SDL_Keycode key = event.key.key;

        if (key == SDLK_TAB || key == SDLK_ESCAPE) {
            closeAll();
            return;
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
                    } else if (key == SDLK_S || key == SDLK_DOWN) {
                        selectedNoteIndex_ = (selectedNoteIndex_ + 1) % count;
                    }
                }
            } else if (activeTab_ == MenuTab::Inventory) {
                if (key == SDLK_A || key == SDLK_LEFT) {
                    selectedInvSlot_ =
                        (selectedInvSlot_ + Inventory::kMaxSlots - 1) %
                        Inventory::kMaxSlots;
                } else if (key == SDLK_D || key == SDLK_RIGHT) {
                    selectedInvSlot_ = (selectedInvSlot_ + 1) % Inventory::kMaxSlots;
                } else if (key == SDLK_W || key == SDLK_UP || key == SDLK_S ||
                           key == SDLK_DOWN) {
                    selectedInvSlot_ = (selectedInvSlot_ + 3) % Inventory::kMaxSlots;
                } else if (key == SDLK_RETURN || key == SDLK_SPACE) {
                    std::string fb;
                    player.inventory().equipOrUseSlot(selectedInvSlot_, player, fb);
                    modalFeedback_ = fb;
                    outFeedback = fb;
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
        if (mode_ == UiMode::PauseMenu) {
            handlePauseMenuClick(clickPos,
                                 viewW,
                                 viewH,
                                 player,
                                 currentRoom,
                                 notebook,
                                 outFeedback);
        } else if (mode_ == UiMode::ChestStorage) {
            handleChestClick(clickPos, viewW, viewH, player, outFeedback);
        } else if (mode_ == UiMode::HexAltar) {
            handleHexAltarClick(clickPos, viewW, viewH, player, hexSystem, outFeedback);
        }
    }
}

void UiSystem::handlePauseMenuClick(Vec2 mousePos,
                                    int viewW,
                                    int viewH,
                                    Player& player,
                                    Room& currentRoom,
                                    const Notebook& notebook,
                                    std::string& outFeedback) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);

    // Close button top-right
    const SDL_FRect closeBtn{panel.x + panel.w - 118.0f, panel.y + 12.0f, 104.0f, 34.0f};
    if (pointInRect(mousePos, closeBtn)) {
        closeAll();
        return;
    }

    // 3 Top Tab headers
    const float tabW = 210.0f;
    for (int t = 0; t < 3; ++t) {
        const SDL_FRect tabRect{
            panel.x + 24.0f + static_cast<float>(t) * (tabW + 12.0f),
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
        // 3x2 Inventory Slot Grid
        constexpr float kCellSize = 86.0f;
        constexpr float kCellGap = 12.0f;
        const float gridX = contentRect.x + 16.0f;
        const float gridY = contentRect.y + 178.0f;

        for (std::size_t i = 0; i < Inventory::kMaxSlots; ++i) {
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

        // Action buttons: [UZYJ/WYPOSAZ] [ZBADAJ] [WYRZUC]
        const float btnY = gridY + 2.0f * (kCellSize + kCellGap) + 8.0f;
        const SDL_FRect useBtn{gridX, btnY, 136.0f, 36.0f};
        const SDL_FRect examBtn{gridX + 146.0f, btnY, 92.0f, 36.0f};
        const SDL_FRect dropBtn{gridX + 248.0f, btnY, 92.0f, 36.0f};

        if (pointInRect(mousePos, useBtn)) {
            std::string fb;
            if (player.inventory().equipOrUseSlot(selectedInvSlot_, player, fb)) {
                modalFeedback_ = fb;
                outFeedback = fb;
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
                outFeedback = modalFeedback_;
                currentRoom.spawnGroundItem(player.position(), *dropped);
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
                return;
            }
        }
    }
}

void UiSystem::handleChestClick(Vec2 mousePos,
                                int viewW,
                                int viewH,
                                Player& player,
                                std::string& outFeedback) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);
    const SDL_FRect closeBtn{panel.x + panel.w - 130.0f, panel.y + 14.0f, 114.0f, 34.0f};
    if (pointInRect(mousePos, closeBtn)) {
        closeAll();
        return;
    }

    // Left: Player 6 slots (3x2)
    constexpr float kCell = 82.0f;
    constexpr float kGap = 12.0f;
    const float invX = panel.x + 42.0f;
    const float invY = panel.y + 132.0f;

    for (std::size_t i = 0; i < Inventory::kMaxSlots; ++i) {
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
                outFeedback = modalFeedback_;
            } else {
                // Partial stack or full chest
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

    // Right: Chest 12 slots (4x3)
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
                modalFeedback_ = "Wyjeto ze Skrzyni: " + itemName;
                outFeedback = modalFeedback_;
            } else {
                chestSlots_[j]->quantity = moving.quantity;
                modalFeedback_ = "Ekwipunek gracza jest pelny [6/6]!";
            }
            return;
        }
    }
}

void UiSystem::handleHexAltarClick(Vec2 mousePos,
                                   int viewW,
                                   int viewH,
                                   Player& player,
                                   HexSystem& hexSystem,
                                   std::string& outFeedback) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);
    const SDL_FRect closeBtn{panel.x + panel.w - 130.0f, panel.y + 14.0f, 114.0f, 34.0f};
    if (pointInRect(mousePos, closeBtn)) {
        closeAll();
        return;
    }

    const auto& catalog = hexSystem.catalog();
    const float startY = panel.y + 108.0f;
    const float cardH = 106.0f;
    const float cardGap = 12.0f;

    for (std::size_t i = 0; i < catalog.size(); ++i) {
        const float cy = startY + static_cast<float>(i) * (cardH + cardGap);
        const SDL_FRect signBtn{
            panel.x + panel.w - 220.0f,
            cy + 30.0f,
            176.0f,
            44.0f,
        };
        if (pointInRect(mousePos, signBtn)) {
            const HexDeal& deal = catalog[i];
            if (hexSystem.isHexActive(deal.id)) {
                modalFeedback_ = "Ten pakt zostal juz przypieczetowany.";
                return;
            }
            if (hexSystem.activateHex(deal.id)) {
                player.recalculateHexEffects(hexSystem);
                modalFeedback_ = "Zawarto pakt: " + deal.name + "!";
                outFeedback = modalFeedback_;
            }
            return;
        }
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

    SDL_SetRenderScale(renderer, scale, scale);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, color.a);
    SDL_RenderDebugText(renderer, (x + 1.5f) / scale, (y + 1.5f) / scale, text.c_str());

    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderDebugText(renderer, x / scale, y / scale, text.c_str());

    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

void UiSystem::drawWrappedText(SDL_Renderer* renderer,
                               float x,
                               float y,
                               float maxWidth,
                               float lineHeight,
                               float scale,
                               ColorRGBA color,
                               const std::string& text) const {
    const float charW = 8.0f * scale;
    const std::size_t maxChars =
        static_cast<std::size_t>(std::max(12.0f, maxWidth / std::max(1.0f, charW)));

    std::istringstream paragraphStream(text);
    std::string paragraph;
    float cursorY = y;

    while (std::getline(paragraphStream, paragraph, '\n')) {
        if (paragraph.empty()) {
            cursorY += lineHeight * 0.65f;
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
                drawText(renderer, x, cursorY, scale, color, line);
                cursorY += lineHeight;
                line = word;
            }
        }

        if (!line.empty()) {
            drawText(renderer, x, cursorY, scale, color, line);
            cursorY += lineHeight;
        }
    }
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

void UiSystem::renderEkgMonitor(SDL_Renderer* renderer,
                                const SDL_FRect& box,
                                const Player& player) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 10, 16, 16, 255);
    SDL_RenderFillRect(renderer, &box);

    // Subtle clinical oscilloscope grid lines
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
    // Left Column: EKG + 3x2 Inventory Grid + Action Buttons
    const SDL_FRect ekgBox{contentRect.x + 16.0f, contentRect.y + 16.0f, 340.0f, 132.0f};
    renderEkgMonitor(renderer, ekgBox, player);

    drawText(renderer,
             contentRect.x + 16.0f,
             contentRect.y + 156.0f,
             1.35f,
             ColorRGBA{195, 205, 222, 255},
             "EKWIPUNEK [6 SLOTOW]:");

    constexpr float kCellSize = 86.0f;
    constexpr float kCellGap = 12.0f;
    const float gridX = contentRect.x + 16.0f;
    const float gridY = contentRect.y + 178.0f;

    const Inventory& inv = player.inventory();
    for (std::size_t i = 0; i < Inventory::kMaxSlots; ++i) {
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

    // 3 Action Buttons below grid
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

    // Examine description box at bottom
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

    // Right Column: 4 Senses Status + Active Hexes List
    const float rightX = contentRect.x + 388.0f;
    const float rightW = contentRect.w - 404.0f;
    const SDL_FRect rightBox{rightX, contentRect.y + 16.0f, rightW, btnY + 36.0f - (contentRect.y + 16.0f)};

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
    std::snprintf(buf, sizeof(buf), "1. Widzenie (Latarka): %.0f px", s.visionRange);
    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 42.0f,
             1.3f,
             senseColor(s.visionRange, PlayerSenses::kBaseVisionRange),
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

    std::snprintf(buf,
                  sizeof(buf),
                  "4. Szosty Zmysl:       %.0f px%s",
                  s.sixthSenseRange,
                  s.sixthSenseHallucinations ? " [HALUCYNACJE!]" : "");
    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 114.0f,
             1.3f,
             s.sixthSenseHallucinations
                 ? ColorRGBA{235, 85, 95, 255}
                 : senseColor(s.sixthSenseRange, PlayerSenses::kBaseSixthSenseRange),
             buf);

    drawText(renderer,
             rightX + 16.0f,
             rightBox.y + 154.0f,
             1.45f,
             ColorRGBA{228, 105, 115, 255},
             "AKTYWNE HEXY (PAKTY):");

    if (hexSystem.activeHexIds().empty()) {
        drawText(renderer,
                 rightX + 16.0f,
                 rightBox.y + 184.0f,
                 1.3f,
                 ColorRGBA{145, 155, 175, 255},
                 "Brak aktywnych paktow. Odwiedz Oltarz w Safe Roomie.");
    } else {
        float hy = rightBox.y + 182.0f;
        for (const auto& id : hexSystem.activeHexIds()) {
            const HexDeal* deal = hexSystem.findDeal(id);
            if (deal == nullptr) {
                continue;
            }
            drawText(renderer,
                     rightX + 16.0f,
                     hy,
                     1.35f,
                     ColorRGBA{245, 215, 130, 255},
                     "* " + deal->name);
            drawText(renderer,
                     rightX + 28.0f,
                     hy + 18.0f,
                     1.15f,
                     ColorRGBA{105, 215, 135, 255},
                     "+ " + deal->boonDescription);
            drawText(renderer,
                     rightX + 28.0f,
                     hy + 34.0f,
                     1.15f,
                     ColorRGBA{235, 95, 95, 255},
                     "- " + deal->priceDescription);
            hy += 56.0f;
        }
    }
}

void UiSystem::renderMapTab(SDL_Renderer* renderer,
                            const SDL_FRect& contentRect,
                            const Player& player,
                            const std::unordered_map<std::string, Room>& rooms,
                            const std::string& currentRoomId) {
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 11, 15, 22, 255);
    SDL_RenderFillRect(renderer, &contentRect);
    SDL_SetRenderDrawColor(renderer, 58, 72, 94, 255);
    SDL_RenderRect(renderer, &contentRect);

    drawText(renderer,
             contentRect.x + 20.0f,
             contentRect.y + 16.0f,
             1.5f,
             ColorRGBA{225, 232, 245, 255},
             "SCHEMAT ODDZIALU (MAPA TAKTYCZNA)");

    // Compute bounding grid of discovered rooms to center schematic cleanly
    int minGx = 0;
    int maxGx = 2;
    int minGy = 0;
    int maxGy = 1;
    bool first = true;
    for (const auto& [id, room] : rooms) {
        if (!room.visited()) {
            continue;
        }
        if (first) {
            minGx = maxGx = room.mapGridX();
            minGy = maxGy = room.mapGridY();
            first = false;
        } else {
            minGx = std::min(minGx, room.mapGridX());
            maxGx = std::max(maxGx, room.mapGridX());
            minGy = std::min(minGy, room.mapGridY());
            maxGy = std::max(maxGy, room.mapGridY());
        }
    }

    constexpr float kNodeW = 190.0f;
    constexpr float kNodeH = 112.0f;
    constexpr float kStepX = 248.0f;
    constexpr float kStepY = 166.0f;

    const float totalMapW =
        static_cast<float>(maxGx - minGx) * kStepX + kNodeW;
    const float totalMapH =
        static_cast<float>(maxGy - minGy) * kStepY + kNodeH;
    const float originX = contentRect.x + (contentRect.w - totalMapW) * 0.5f;
    const float originY = contentRect.y + (contentRect.h - totalMapH) * 0.5f - 10.0f;

    auto nodeRectFor = [&](const Room& r) {
        return SDL_FRect{
            originX + static_cast<float>(r.mapGridX() - minGx) * kStepX,
            originY + static_cast<float>(r.mapGridY() - minGy) * kStepY,
            kNodeW,
            kNodeH,
        };
    };

    // 1. Draw doorway connectors from discovered rooms
    for (const auto& [id, room] : rooms) {
        if (!room.visited()) {
            continue;
        }
        const SDL_FRect fromRect = nodeRectFor(room);
        const Vec2 fromCenter{fromRect.x + fromRect.w * 0.5f, fromRect.y + fromRect.h * 0.5f};

        for (const auto& door : room.doors()) {
            const auto targetIt = rooms.find(door.targetRoomId);
            if (targetIt == rooms.end()) {
                continue;
            }
            const Room& targetRoom = targetIt->second;
            const SDL_FRect toRect = nodeRectFor(targetRoom);
            const Vec2 toCenter{toRect.x + toRect.w * 0.5f, toRect.y + toRect.h * 0.5f};

            if (targetRoom.visited()) {
                SDL_SetRenderDrawColor(renderer,
                                       door.unlocked ? 150 : 230,
                                       door.unlocked ? 170 : 65,
                                       door.unlocked ? 195 : 70,
                                       255);
                SDL_RenderLine(renderer, fromCenter.x, fromCenter.y, toCenter.x, toCenter.y);
            } else {
                // Short mystery stub toward UNDISCOVERED room without revealing it
                const Vec2 dir = (toCenter - fromCenter).normalized();
                const Vec2 stubStart =
                    fromCenter + Vec2{dir.x * (kNodeW * 0.5f), dir.y * (kNodeH * 0.5f)};
                const Vec2 stubEnd = stubStart + dir * 28.0f;
                SDL_SetRenderDrawColor(renderer,
                                       door.unlocked ? 140 : 230,
                                       door.unlocked ? 145 : 65,
                                       door.unlocked ? 160 : 70,
                                       255);
                SDL_RenderLine(renderer, stubStart.x, stubStart.y, stubEnd.x, stubEnd.y);
                drawText(renderer,
                         stubEnd.x - 4.0f,
                         stubEnd.y - 8.0f,
                         1.35f,
                         door.unlocked ? ColorRGBA{185, 195, 210, 255}
                                       : ColorRGBA{240, 80, 85, 255},
                         door.unlocked ? "?" : "LOCK");
            }
        }
    }

    // 2. Draw discovered rooms (UNDISCOVERED stays hidden!)
    for (const auto& [id, room] : rooms) {
        const RoomMapStatus status = room.mapStatus();
        if (status == RoomMapStatus::Undiscovered) {
            continue;
        }

        const SDL_FRect box = nodeRectFor(room);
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
                 box.x + 8.0f,
                 box.y + 8.0f,
                 1.25f,
                 ColorRGBA{245, 246, 250, 255},
                 room.name());

        drawText(renderer,
                 box.x + 8.0f,
                 box.y + box.h - 20.0f,
                 1.15f,
                 ColorRGBA{220, 228, 240, 220},
                 status == RoomMapStatus::Cleared ? "CLEARED" : "VISITED (!)");

        // Safe Room Crest Icon
        if (room.isSafeRoom()) {
            const SDL_FRect badge{box.x + box.w - 64.0f, box.y + 28.0f, 54.0f, 24.0f};
            SDL_SetRenderDrawColor(renderer, 42, 130, 84, 255);
            SDL_RenderFillRect(renderer, &badge);
            SDL_SetRenderDrawColor(renderer, 245, 215, 110, 255);
            SDL_RenderRect(renderer, &badge);
            drawText(renderer,
                     badge.x + 6.0f,
                     badge.y + 6.0f,
                     1.2f,
                     ColorRGBA{255, 238, 150, 255},
                     "SAFE");
        }

        // Player live position marker inside current room
        if (id == currentRoomId) {
            const float roomWorldW =
                std::max(1.0f, static_cast<float>(room.width()) * Room::kTileSize);
            const float roomWorldH =
                std::max(1.0f, static_cast<float>(room.height()) * Room::kTileSize);
            const float normX = std::clamp(player.position().x / roomWorldW, 0.1f, 0.9f);
            const float normY = std::clamp(player.position().y / roomWorldH, 0.25f, 0.78f);

            const float px = box.x + normX * box.w;
            const float py = box.y + normY * box.h;
            const float pulse = 5.0f + std::sin(uiPulseTime_ * 6.0f) * 1.8f;

            const SDL_FRect pOuter{px - pulse, py - pulse, pulse * 2.0f, pulse * 2.0f};
            SDL_SetRenderDrawColor(renderer, 255, 245, 160, 255);
            SDL_RenderFillRect(renderer, &pOuter);
        }
    }

    // Legend at bottom of Map tab
    const float legY = contentRect.y + contentRect.h - 32.0f;
    drawText(renderer,
             contentRect.x + 20.0f,
             legY,
             1.25f,
             ColorRGBA{242, 100, 105, 255},
             "[CZERWONY] Pozostaly itemy/wrogowie/zamki");
    drawText(renderer,
             contentRect.x + 390.0f,
             legY,
             1.25f,
             ColorRGBA{105, 185, 250, 255},
             "[NIEBIESKI] Wyczyszczony (CLEARED)");
    drawText(renderer,
             contentRect.x + 715.0f,
             legY,
             1.25f,
             ColorRGBA{255, 235, 145, 255},
             "[SAFE] Azyl  [PUNKT] Gracz");
}

void UiSystem::renderNotebookTab(SDL_Renderer* renderer,
                                 const SDL_FRect& contentRect,
                                 const Notebook& notebook) {
    const SDL_FRect leftPane{
        contentRect.x + 12.0f,
        contentRect.y + 12.0f,
        320.0f,
        contentRect.h - 24.0f,
    };
    const SDL_FRect rightPane{
        contentRect.x + 344.0f,
        contentRect.y + 12.0f,
        contentRect.w - 356.0f,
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
                  "ZEBRANE STRONY (%zu / %zu)",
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
                        "Rozgladaj sie za jasnymi kartkami papieru w pokojach i podnos je klawiszem [E].");
        return;
    }

    if (selectedNoteIndex_ >= ids.size()) {
        selectedNoteIndex_ = 0;
    }

    const float listStartY = leftPane.y + 44.0f;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const NoteEntry* entry = notebook.findNote(ids[i]);
        if (entry == nullptr) {
            continue;
        }

        const bool sel = (i == selectedNoteIndex_);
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

        drawText(renderer,
                 rowRect.x + 10.0f,
                 rowRect.y + 12.0f,
                 1.25f,
                 sel ? ColorRGBA{250, 232, 165, 255} : ColorRGBA{200, 208, 220, 255},
                 entry->title);
    }

    if (const NoteEntry* activeNote = notebook.findNote(ids[selectedNoteIndex_]);
        activeNote != nullptr) {
        drawText(renderer,
                 rightPane.x + 24.0f,
                 rightPane.y + 22.0f,
                 1.75f,
                 ColorRGBA{244, 222, 162, 255},
                 activeNote->title);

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

void UiSystem::renderPauseMenu(SDL_Renderer* renderer,
                               int viewW,
                               int viewH,
                               const AssetManager& assets,
                               const Player& player,
                               const std::unordered_map<std::string, Room>& rooms,
                               const std::string& currentRoomId,
                               const HexSystem& hexSystem,
                               const Notebook& notebook) {
    const SDL_FRect panel = computePanelRect(viewW, viewH);

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 12, 15, 22, 245);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 96, 110, 136, 255);
    SDL_RenderRect(renderer, &panel);

    constexpr const char* kTabNames[3] = {
        "1. EKWIPUNEK",
        "2. MAPA",
        "3. NOTATNIK",
    };
    const float tabW = 210.0f;
    for (int t = 0; t < 3; ++t) {
        const bool active = (static_cast<int>(activeTab_) == t);
        const SDL_FRect tabRect{
            panel.x + 24.0f + static_cast<float>(t) * (tabW + 12.0f),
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
                 tabRect.x + 24.0f,
                 tabRect.y + 12.0f,
                 1.4f,
                 active ? ColorRGBA{250, 225, 140, 255} : ColorRGBA{175, 185, 205, 255},
                 kTabNames[t]);
    }

    drawText(renderer,
             panel.x + 700.0f,
             panel.y + 22.0f,
             1.25f,
             ColorRGBA{160, 172, 192, 255},
             "[Q / E] Zmien zakladke");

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
            renderMapTab(renderer, contentRect, player, rooms, currentRoomId);
            break;
        case MenuTab::Notebook:
            renderNotebookTab(renderer, contentRect, notebook);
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

    drawText(renderer,
             invX,
             invY - 28.0f,
             1.4f,
             ColorRGBA{205, 215, 230, 255},
             "TWOJ EKWIPUNEK [6] (Kliknij -> Schowaj):");

    const Inventory& inv = player.inventory();
    for (std::size_t i = 0; i < Inventory::kMaxSlots; ++i) {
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
    const SDL_FRect panel = computePanelRect(viewW, viewH);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 18, 10, 16, 248);
    SDL_RenderFillRect(renderer, &panel);
    SDL_SetRenderDrawColor(renderer, 188, 56, 78, 255);
    SDL_RenderRect(renderer, &panel);

    drawText(renderer,
             panel.x + 32.0f,
             panel.y + 18.0f,
             1.85f,
             ColorRGBA{242, 92, 108, 255},
             "OLTARZ HEXOW - WSZYSTKO MA SWOJA CENE");
    drawText(renderer,
             panel.x + 32.0f,
             panel.y + 52.0f,
             1.3f,
             ColorRGBA{205, 185, 195, 255},
             "Poswiec czesc jednego ze zmyslow na stale, aby zyskac nieludzki dar.");

    const SDL_FRect closeBtn{panel.x + panel.w - 130.0f, panel.y + 14.0f, 114.0f, 34.0f};
    SDL_SetRenderDrawColor(renderer, 48, 20, 26, 255);
    SDL_RenderFillRect(renderer, &closeBtn);
    SDL_SetRenderDrawColor(renderer, 205, 85, 95, 255);
    SDL_RenderRect(renderer, &closeBtn);
    drawText(renderer,
             closeBtn.x + 12.0f,
             closeBtn.y + 10.0f,
             1.25f,
             ColorRGBA{245, 225, 225, 255},
             "ODEJDZ");

    const auto& catalog = hexSystem.catalog();
    const float startY = panel.y + 98.0f;
    const float cardH = 106.0f;
    const float cardGap = 12.0f;

    for (std::size_t i = 0; i < catalog.size(); ++i) {
        const HexDeal& deal = catalog[i];
        const bool active = hexSystem.isHexActive(deal.id);
        const float cy = startY + static_cast<float>(i) * (cardH + cardGap);

        const SDL_FRect card{panel.x + 28.0f, cy, panel.w - 56.0f, cardH};
        SDL_SetRenderDrawColor(
            renderer, active ? 38 : 26, active ? 18 : 16, active ? 26 : 24, 255);
        SDL_RenderFillRect(renderer, &card);
        SDL_SetRenderDrawColor(
            renderer, active ? 240 : 120, active ? 180 : 62, active ? 85 : 80, 255);
        SDL_RenderRect(renderer, &card);

        drawText(renderer,
                 card.x + 16.0f,
                 card.y + 12.0f,
                 1.5f,
                 ColorRGBA{248, 222, 148, 255},
                 deal.name);
        drawText(renderer,
                 card.x + 16.0f,
                 card.y + 42.0f,
                 1.25f,
                 ColorRGBA{95, 225, 135, 255},
                 "DAR:  " + deal.boonDescription);
        drawText(renderer,
                 card.x + 16.0f,
                 card.y + 68.0f,
                 1.25f,
                 ColorRGBA{242, 92, 98, 255},
                 "CENA: " + deal.priceDescription);

        const SDL_FRect signBtn{
            panel.x + panel.w - 220.0f,
            cy + 30.0f,
            176.0f,
            44.0f,
        };
        SDL_SetRenderDrawColor(
            renderer, active ? 42 : 98, active ? 42 : 24, active ? 48 : 34, 255);
        SDL_RenderFillRect(renderer, &signBtn);
        SDL_SetRenderDrawColor(
            renderer, active ? 140 : 240, active ? 140 : 95, active ? 145 : 105, 255);
        SDL_RenderRect(renderer, &signBtn);

        drawText(renderer,
                 signBtn.x + (active ? 16.0f : 26.0f),
                 signBtn.y + 15.0f,
                 1.3f,
                 active ? ColorRGBA{185, 190, 200, 255} : ColorRGBA{255, 232, 220, 255},
                 active ? "PAKT AKTYWNY" : "ZLOZ PRZYSIEGE");
    }

    drawText(renderer,
             panel.x + 32.0f,
             panel.y + panel.h - 28.0f,
             1.3f,
             ColorRGBA{245, 215, 140, 255},
             modalFeedback_);
}

void UiSystem::render(SDL_Renderer* renderer,
                      const AssetManager& assets,
                      const Player& player,
                      const std::unordered_map<std::string, Room>& rooms,
                      const std::string& currentRoomId,
                      const HexSystem& hexSystem,
                      const Notebook& notebook) {
    if (mode_ == UiMode::None || renderer == nullptr) {
        return;
    }

    int viewW = 1280;
    int viewH = 720;
    SDL_GetRenderOutputSize(renderer, &viewW, &viewH);

    // Dimmed backdrop behind modal UI
    const SDL_FRect backdrop{
        0.0f,
        0.0f,
        static_cast<float>(viewW),
        static_cast<float>(viewH),
    };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 3, 5, 10, 175);
    SDL_RenderFillRect(renderer, &backdrop);

    switch (mode_) {
        case UiMode::PauseMenu:
            renderPauseMenu(renderer,
                            viewW,
                            viewH,
                            assets,
                            player,
                            rooms,
                            currentRoomId,
                            hexSystem,
                            notebook);
            break;
        case UiMode::ChestStorage:
            renderChestModal(renderer, viewW, viewH, assets, player);
            break;
        case UiMode::HexAltar:
            renderHexAltarModal(renderer, viewW, viewH, hexSystem);
            break;
        case UiMode::None:
            break;
    }
}

} // namespace hackathon
