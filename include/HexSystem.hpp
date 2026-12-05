#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace hackathon {

struct HexDeal {
    std::string id;
    std::string name;
    std::string priceDescription;
    std::string boonDescription;

    // Sense modifiers (4 Senses: Vision, Speed, Health, Sixth Sense)
    float visionMultiplier = 1.0f;
    float visionFovMultiplier = 1.0f;
    int visionFovKeepHalf = 0; // -1 = only left half, +1 = only right half, 0 = full cone
    float moveSpeedMultiplier = 1.0f;
    float maxHealthDelta = 0.0f;
    float sixthSenseMultiplier = 1.0f;
    bool causesHallucinations = false;
    bool disablesSixthSense = false;

    // Permanent pacts / buffs
    float meleeDamageMultiplier = 1.0f;
    bool meleeReinforced = false;
    float pistolDamageMultiplier = 1.0f;
    float pistolNoiseMultiplier = 1.0f;
    float pistolReloadMultiplier = 1.0f;
    float healOnKill = 0.0f;
    bool sixthSenseThroughWalls = false;

    // Inventory / movement / hazard modifiers
    int inventorySlotsDelta = 0; // Negative values permanently shrink the backpack
    bool silentSteps = false;
    bool glassImmune = false;
    bool disablesFlashlight = false;
    bool echolocationActive = false;
};

class HexSystem {
public:
    HexSystem() = default;

    bool loadCatalog(const std::filesystem::path& filePath);
    void buildFallbackCatalog();
    void resetActiveHexes();

    [[nodiscard]] const std::vector<HexDeal>& catalog() const { return catalog_; }
    [[nodiscard]] const std::vector<std::string>& activeHexIds() const {
        return activeHexIds_;
    }
    [[nodiscard]] bool isHexActive(const std::string& hexId) const;
    bool activateHex(const std::string& hexId);
    [[nodiscard]] const HexDeal* findDeal(const std::string& hexId) const;

private:
    std::vector<HexDeal> catalog_;
    std::vector<std::string> activeHexIds_;
};

} // namespace hackathon
