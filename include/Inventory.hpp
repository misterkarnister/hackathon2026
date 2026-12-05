#pragma once

#include "Item.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>

namespace hackathon {

class Player;

class Inventory {
public:
    static constexpr std::size_t kMaxSlots = 6;

    Inventory() = default;

    void clear();

    [[nodiscard]] bool tryAddItem(const ItemInstance& incoming);
    bool transferIn(ItemInstance& inOutItem);
    bool equipOrUseSlot(std::size_t slotIndex, Player& player, std::string& outFeedback);
    std::optional<ItemInstance> dropSlot(std::size_t slotIndex);

    bool damageEquippedMelee(bool& outBroken);
    bool consumeEquippedPistolAmmo();
    bool reloadPistol(std::string& outFeedback);

    [[nodiscard]] bool hasKey(const std::string& keyId) const;
    [[nodiscard]] int totalReservePistolAmmo() const;
    [[nodiscard]] std::size_t occupiedCount() const;

    [[nodiscard]] const std::optional<ItemInstance>& slot(std::size_t index) const;
    [[nodiscard]] std::optional<std::size_t> equippedSlot() const { return equippedSlot_; }
    [[nodiscard]] const ItemInstance* equippedItem() const;

    void cycleWeaponSlots(int direction);

private:
    std::array<std::optional<ItemInstance>, kMaxSlots> slots_{};
    std::optional<std::size_t> equippedSlot_{};
};

} // namespace hackathon
