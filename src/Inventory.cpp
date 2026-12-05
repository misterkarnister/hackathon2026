#include "Inventory.hpp"

#include "Player.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

namespace hackathon {

void Inventory::clear() {
    for (auto& s : slots_) {
        s.reset();
    }
    capacity_ = kMaxSlots;
    equippedSlot_.reset();
}

void Inventory::setCapacity(std::size_t capacity) {
    capacity_ = std::clamp<std::size_t>(capacity, 1, kMaxSlots);
    if (equippedSlot_.has_value() && *equippedSlot_ >= capacity_) {
        equippedSlot_.reset();
    }
}

std::vector<ItemInstance> Inventory::takeOverflowItems() {
    std::vector<ItemInstance> overflow;
    for (std::size_t i = capacity_; i < kMaxSlots; ++i) {
        if (slots_[i].has_value()) {
            overflow.push_back(std::move(*slots_[i]));
            slots_[i].reset();
        }
    }
    return overflow;
}

bool Inventory::tryAddItem(const ItemInstance& incoming) {
    ItemInstance copy = incoming;
    return transferIn(copy);
}

bool Inventory::transferIn(ItemInstance& inOutItem) {
    if (inOutItem.type == ItemType::PistolAmmo) {
        for (std::size_t i = 0; i < capacity_; ++i) {
            auto& slotOpt = slots_[i];
            if (slotOpt.has_value() && slotOpt->type == ItemType::PistolAmmo &&
                slotOpt->quantity < slotOpt->maxStack) {
                const int space = slotOpt->maxStack - slotOpt->quantity;
                const int transfer = std::min(space, inOutItem.quantity);
                slotOpt->quantity += transfer;
                inOutItem.quantity -= transfer;
                if (inOutItem.quantity <= 0) {
                    return true;
                }
            }
        }

        for (std::size_t i = 0; i < capacity_; ++i) {
            if (!slots_[i].has_value()) {
                slots_[i] = inOutItem;
                inOutItem.quantity = 0;
                return true;
            }
        }
        return false;
    }

    for (std::size_t i = 0; i < capacity_; ++i) {
        if (!slots_[i].has_value()) {
            slots_[i] = inOutItem;
            if (!equippedSlot_.has_value() && inOutItem.isWeapon()) {
                equippedSlot_ = i;
            }
            return true;
        }
    }

    return false;
}

bool Inventory::equipOrUseSlot(std::size_t slotIndex,
                               Player& player,
                               std::string& outFeedback) {
    if (slotIndex >= capacity_ || !slots_[slotIndex].has_value()) {
        return false;
    }

    ItemInstance& item = *slots_[slotIndex];
    switch (item.type) {
        case ItemType::MeleeWeapon:
        case ItemType::Pistol:
            if (equippedSlot_.has_value() && *equippedSlot_ == slotIndex) {
                equippedSlot_.reset();
                outFeedback = "Schowano bron: " + item.name;
            } else {
                equippedSlot_ = slotIndex;
                outFeedback = "Wyposazono: " + item.name;
            }
            return true;

        case ItemType::Medkit: {
            if (player.senses().health >= player.senses().maxHealth - 0.1f) {
                outFeedback = "Zdrowie jest juz pelne";
                return false;
            }
            const float healed = player.heal(item.healAmount);
            char buf[96]{};
            std::snprintf(buf, sizeof(buf), "Uzyto: Apteczka (+%.0f HP)", healed);
            outFeedback = buf;
            slots_[slotIndex].reset();
            if (equippedSlot_.has_value() && *equippedSlot_ == slotIndex) {
                equippedSlot_.reset();
            }
            return true;
        }

        case ItemType::PistolAmmo:
            return reloadPistol(outFeedback);

        case ItemType::Key:
            outFeedback = "Klucz otwiera zamkniete drzwi: " + item.name;
            return true;
    }

    return false;
}

std::optional<ItemInstance> Inventory::dropSlot(std::size_t slotIndex) {
    if (slotIndex >= capacity_ || !slots_[slotIndex].has_value()) {
        return std::nullopt;
    }

    std::optional<ItemInstance> dropped = std::move(slots_[slotIndex]);
    slots_[slotIndex].reset();
    if (equippedSlot_.has_value() && *equippedSlot_ == slotIndex) {
        equippedSlot_.reset();
    }
    return dropped;
}

bool Inventory::damageEquippedMelee(bool& outBroken) {
    outBroken = false;
    if (!equippedSlot_.has_value() || *equippedSlot_ >= capacity_) {
        return false;
    }

    auto& slotOpt = slots_[*equippedSlot_];
    if (!slotOpt.has_value() || slotOpt->type != ItemType::MeleeWeapon) {
        return false;
    }

    slotOpt->durability = std::max(0, slotOpt->durability - 1);
    if (slotOpt->durability <= 0) {
        slotOpt.reset();
        equippedSlot_.reset();
        outBroken = true;
    }
    return true;
}

bool Inventory::consumeEquippedPistolAmmo() {
    if (!equippedSlot_.has_value() || *equippedSlot_ >= capacity_) {
        return false;
    }

    auto& slotOpt = slots_[*equippedSlot_];
    if (!slotOpt.has_value() || slotOpt->type != ItemType::Pistol) {
        return false;
    }

    if (slotOpt->ammo <= 0) {
        return false;
    }

    --slotOpt->ammo;
    return true;
}

bool Inventory::reloadPistol(std::string& outFeedback) {
    ItemInstance* pistol = nullptr;
    if (equippedSlot_.has_value() && *equippedSlot_ < capacity_ &&
        slots_[*equippedSlot_].has_value() &&
        slots_[*equippedSlot_]->type == ItemType::Pistol) {
        pistol = &(*slots_[*equippedSlot_]);
    } else {
        for (std::size_t i = 0; i < capacity_; ++i) {
            auto& slotOpt = slots_[i];
            if (slotOpt.has_value() && slotOpt->type == ItemType::Pistol) {
                pistol = &(*slotOpt);
                break;
            }
        }
    }

    if (pistol == nullptr) {
        outFeedback = "Brak pistoletu w ekwipunku";
        return false;
    }

    int needed = pistol->maxAmmo - pistol->ammo;
    if (needed <= 0) {
        outFeedback = "Magazynek jest juz pelny";
        return false;
    }

    int loaded = 0;
    for (std::size_t i = 0; i < capacity_ && needed > 0; ++i) {
        if (!slots_[i].has_value() || slots_[i]->type != ItemType::PistolAmmo) {
            continue;
        }
        const int take = std::min(needed, slots_[i]->quantity);
        pistol->ammo += take;
        slots_[i]->quantity -= take;
        needed -= take;
        loaded += take;
        if (slots_[i]->quantity <= 0) {
            slots_[i].reset();
        }
    }

    if (loaded <= 0) {
        outFeedback = "Brak zapasowej amunicji 9mm!";
        return false;
    }

    outFeedback = "Przeladowano pistolet (+" + std::to_string(loaded) + " nab.)";
    return true;
}

bool Inventory::hasKey(const std::string& keyId) const {
    if (keyId.empty()) {
        return true;
    }
    for (std::size_t i = 0; i < capacity_; ++i) {
        const auto& slotOpt = slots_[i];
        if (slotOpt.has_value() && slotOpt->type == ItemType::Key &&
            slotOpt->keyId == keyId) {
            return true;
        }
    }
    return false;
}

bool Inventory::hasPistol() const {
    for (std::size_t i = 0; i < capacity_; ++i) {
        const auto& slotOpt = slots_[i];
        if (slotOpt.has_value() && slotOpt->type == ItemType::Pistol) {
            return true;
        }
    }
    return false;
}

int Inventory::totalReservePistolAmmo() const {
    int total = 0;
    for (std::size_t i = 0; i < capacity_; ++i) {
        const auto& slotOpt = slots_[i];
        if (slotOpt.has_value() && slotOpt->type == ItemType::PistolAmmo) {
            total += slotOpt->quantity;
        }
    }
    return total;
}

std::size_t Inventory::occupiedCount() const {
    std::size_t count = 0;
    for (std::size_t i = 0; i < capacity_; ++i) {
        if (slots_[i].has_value()) {
            ++count;
        }
    }
    return count;
}

const std::optional<ItemInstance>& Inventory::slot(std::size_t index) const {
    static const std::optional<ItemInstance> kEmpty{};
    if (index >= capacity_) {
        return kEmpty;
    }
    return slots_[index];
}

const ItemInstance* Inventory::equippedItem() const {
    if (!equippedSlot_.has_value() || *equippedSlot_ >= capacity_) {
        return nullptr;
    }
    const auto& slotOpt = slots_[*equippedSlot_];
    return slotOpt.has_value() ? &(*slotOpt) : nullptr;
}

void Inventory::cycleWeaponSlots(int direction) {
    if (direction == 0) {
        return;
    }

    const int capacity = static_cast<int>(capacity_);
    const int step = direction > 0 ? 1 : -1;
    const int start = equippedSlot_.has_value()
                          ? static_cast<int>(*equippedSlot_)
                          : (step > 0 ? -1 : capacity);

    for (std::size_t attempt = 0; attempt < capacity_; ++attempt) {
        const int idx =
            (start + step * static_cast<int>(attempt + 1) + capacity * 2) % capacity;
        const auto& slotOpt = slots_[static_cast<std::size_t>(idx)];
        if (slotOpt.has_value() && slotOpt->isWeapon()) {
            equippedSlot_ = static_cast<std::size_t>(idx);
            return;
        }
    }
}

} // namespace hackathon
