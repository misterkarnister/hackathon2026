#pragma once

#include "Types.hpp"

#include <cstdint>
#include <string>

namespace hackathon {

enum class ItemType : std::uint8_t {
    MeleeWeapon = 0,
    Pistol,
    PistolAmmo,
    Medkit,
    Key,
};

struct ItemInstance {
    ItemType type = ItemType::Medkit;
    std::string id;
    std::string name;
    std::string description;

    int durability = 0;
    int maxDurability = 0;

    int ammo = 0;
    int maxAmmo = 0;

    int quantity = 1;
    int maxStack = 1;

    float damage = 0.0f;
    float range = 0.0f;
    float healAmount = 0.0f;

    std::string keyId;

    [[nodiscard]] bool isWeapon() const {
        return type == ItemType::MeleeWeapon || type == ItemType::Pistol;
    }

    [[nodiscard]] const char* textureKey() const {
        switch (type) {
            case ItemType::MeleeWeapon:
                return id == "melee_knife" ? "item_knife" : "item_melee";
            case ItemType::Pistol:
                return "item_pistol";
            case ItemType::PistolAmmo:
                return "item_ammo";
            case ItemType::Medkit:
                return "item_medkit";
            case ItemType::Key:
                return "item_key";
        }
        return "placeholder";
    }
};

struct GroundItem {
    Vec2 position{};
    ItemInstance item{};
};

inline ItemInstance makeMeleePipe(int durability = 10) {
    ItemInstance item;
    item.type = ItemType::MeleeWeapon;
    item.id = "melee_pipe";
    item.name = "Zardzewiala Rura";
    item.description = "Cicha bron biala o krotkim zasiegu. Peka po zuzyciu.";
    item.durability = durability;
    item.maxDurability = 10;
    item.damage = 35.0f;
    item.range = 76.0f;
    return item;
}

inline ItemInstance makeKnife(int durability = 12) {
    ItemInstance item;
    item.type = ItemType::MeleeWeapon;
    item.id = "melee_knife";
    item.name = "Ostry Noz";
    item.description = "Szybkie, ciche ciecie na bliski dystans. Wytrzymalszy od rury.";
    item.durability = durability;
    item.maxDurability = 12;
    item.damage = 30.0f;
    item.range = 64.0f;
    return item;
}

inline ItemInstance makePistol(int initialAmmo = 6) {
    ItemInstance item;
    item.type = ItemType::Pistol;
    item.id = "pistol_9mm";
    item.name = "Pistolet 9mm";
    item.description = "Duzy zasieg i sila ognia, ale huk wystrzalu sciaga wrogow.";
    item.ammo = initialAmmo;
    item.maxAmmo = 10;
    item.damage = 55.0f;
    item.range = 540.0f;
    return item;
}

inline ItemInstance makePistolAmmo(int rounds = 8) {
    ItemInstance item;
    item.type = ItemType::PistolAmmo;
    item.id = "ammo_9mm";
    item.name = "Amunicja 9mm";
    item.description = "Zapasowe naboje 9mm do pistoletu. Przeladuj klawiszem [R].";
    item.quantity = rounds;
    item.maxStack = 20;
    return item;
}

inline ItemInstance makeMedkit(float healAmount = 45.0f) {
    ItemInstance item;
    item.type = ItemType::Medkit;
    item.id = "medkit";
    item.name = "Apteczka";
    item.description = "Opatrunek polowy przywracajacy 45 punktow zdrowia.";
    item.healAmount = healAmount;
    return item;
}

inline ItemInstance makeKey(const std::string& keyId,
                            const std::string& displayName = "Klucz Oddzialowy") {
    ItemInstance item;
    item.type = ItemType::Key;
    item.id = "key_" + keyId;
    item.name = displayName;
    item.description = "Stary metalowy klucz otwierajacy zamkniete przejscie.";
    item.keyId = keyId;
    return item;
}

} // namespace hackathon
