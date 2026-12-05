#include "HexSystem.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace hackathon {

namespace {

std::string trim(const std::string& input) {
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = input.find_last_not_of(" \t\r\n");
    return input.substr(first, last - first + 1);
}

} // namespace

bool HexSystem::loadCatalog(const std::filesystem::path& filePath) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        buildFallbackCatalog();
        return false;
    }

    catalog_.clear();
    HexDeal current{};
    bool inBlock = false;

    std::string rawLine;
    while (std::getline(file, rawLine)) {
        const std::string line = trim(rawLine);
        if (line.empty() || line[0] == '#') {
            continue;
        }

        std::istringstream iss(line);
        std::string key;
        iss >> key;

        if (key == "hex_begin") {
            current = HexDeal{};
            iss >> current.id;
            inBlock = !current.id.empty();
            continue;
        }

        if (key == "hex_end") {
            if (inBlock && !current.id.empty()) {
                catalog_.push_back(std::move(current));
            }
            inBlock = false;
            continue;
        }

        if (!inBlock) {
            continue;
        }

        if (key == "name") {
            std::string rest;
            std::getline(iss, rest);
            current.name = trim(rest);
        } else if (key == "price") {
            std::string rest;
            std::getline(iss, rest);
            current.priceDescription = trim(rest);
        } else if (key == "boon") {
            std::string rest;
            std::getline(iss, rest);
            current.boonDescription = trim(rest);
        } else if (key == "vision_mult") {
            iss >> current.visionMultiplier;
        } else if (key == "fov_mult") {
            iss >> current.visionFovMultiplier;
        } else if (key == "fov_keep_half") {
            std::string side;
            if (iss >> side) {
                if (side == "right") {
                    current.visionFovKeepHalf = 1;
                } else if (side == "left") {
                    current.visionFovKeepHalf = -1;
                }
            }
        } else if (key == "speed_mult") {
            iss >> current.moveSpeedMultiplier;
        } else if (key == "max_hp_delta") {
            iss >> current.maxHealthDelta;
        } else if (key == "sixth_sense_mult") {
            iss >> current.sixthSenseMultiplier;
        } else if (key == "sixth_sense_through_walls") {
            int flag = 0;
            if (iss >> flag) {
                current.sixthSenseThroughWalls = (flag != 0);
            }
        } else if (key == "hallucinations") {
            int flag = 0;
            if (iss >> flag) {
                current.causesHallucinations = (flag != 0);
            }
        } else if (key == "disable_sixth_sense") {
            int flag = 0;
            if (iss >> flag) {
                current.disablesSixthSense = (flag != 0);
            }
        } else if (key == "melee_dmg_mult") {
            iss >> current.meleeDamageMultiplier;
        } else if (key == "melee_reinforced") {
            int flag = 0;
            if (iss >> flag) {
                current.meleeReinforced = (flag != 0);
            }
        } else if (key == "pistol_dmg_mult") {
            iss >> current.pistolDamageMultiplier;
        } else if (key == "pistol_noise_mult") {
            iss >> current.pistolNoiseMultiplier;
        } else if (key == "pistol_reload_mult") {
            iss >> current.pistolReloadMultiplier;
        } else if (key == "inventory_slots_delta") {
            iss >> current.inventorySlotsDelta;
        } else if (key == "silent_steps") {
            int flag = 0;
            if (iss >> flag) {
                current.silentSteps = (flag != 0);
            }
        } else if (key == "glass_immune") {
            int flag = 0;
            if (iss >> flag) {
                current.glassImmune = (flag != 0);
            }
        } else if (key == "disable_flashlight") {
            int flag = 0;
            if (iss >> flag) {
                current.disablesFlashlight = (flag != 0);
            }
        } else if (key == "echolocation") {
            int flag = 0;
            if (iss >> flag) {
                current.echolocationActive = (flag != 0);
            }
        } else if (key == "heal_on_kill") {
            iss >> current.healOnKill;
        }
    }

    if (catalog_.empty()) {
        buildFallbackCatalog();
        return false;
    }

    return true;
}

void HexSystem::buildFallbackCatalog() {
    catalog_.clear();

    HexDeal lostEye;
    lostEye.id = "utracone_oko";
    lostEye.name = "Pakt Utraconego Oka";
    lostEye.priceDescription = "POLE WIDZENIA -50% (wycieta lewa polowa snopa)";
    lostEye.boonDescription = "Bron biala +100% obrazen i 2x mniejsze zuzycie";
    lostEye.visionFovMultiplier = 0.50f;
    lostEye.visionFovKeepHalf = 1;
    lostEye.meleeDamageMultiplier = 2.00f;
    lostEye.meleeReinforced = true;
    catalog_.push_back(lostEye);

    HexDeal leadFeet;
    leadFeet.id = "olowiane_nogi";
    leadFeet.name = "Pakt Olowianych Nog";
    leadFeet.priceDescription = "PREDKOSC -28% (wolniejszy chod)";
    leadFeet.boonDescription = "Pistolet +65% obrazen i -40% halasu strzalu";
    leadFeet.moveSpeedMultiplier = 0.72f;
    leadFeet.pistolDamageMultiplier = 1.65f;
    leadFeet.pistolNoiseMultiplier = 0.60f;
    catalog_.push_back(leadFeet);

    HexDeal glassBlood;
    glassBlood.id = "krwawe_szklo";
    glassBlood.name = "Pakt Krwawego Szkla";
    glassBlood.priceDescription = "ZDROWIE -35 Max HP (kruche cialo)";
    glassBlood.boonDescription = "Widzenie +40% zasiegu oraz Predkosc +24%";
    glassBlood.maxHealthDelta = -35.0f;
    glassBlood.visionMultiplier = 1.40f;
    glassBlood.moveSpeedMultiplier = 1.24f;
    catalog_.push_back(glassBlood);

    HexDeal splitMind;
    splitMind.id = "rozdwojona_jazn";
    splitMind.name = "Pakt Rozdwojonej Jazni";
    splitMind.priceDescription = "SZOSTY ZMYSL: falszywe czerwone pulsy za scianami";
    splitMind.boonDescription = "Szosty Zmysl +65% zasiegu i +14 HP za zabojstwo";
    splitMind.sixthSenseMultiplier = 1.65f;
    splitMind.causesHallucinations = true;
    splitMind.healOnKill = 14.0f;
    catalog_.push_back(splitMind);

    HexDeal trial;
    trial.id = "pakt_proby";
    trial.name = "Pakt Proby";
    trial.priceDescription = "ZDROWIE -15 Max HP (oslabienie ciala)";
    trial.boonDescription =
        "Widzenie +20%, Predkosc +15%, Szosty Zmysl +25% i +5 HP za zabicie";
    trial.maxHealthDelta = -15.0f;
    trial.visionMultiplier = 1.20f;
    trial.moveSpeedMultiplier = 1.15f;
    trial.sixthSenseMultiplier = 1.25f;
    trial.healOnKill = 5.0f;
    catalog_.push_back(trial);

    HexDeal crushedHand;
    crushedHand.id = "zmiazdzona_dlon";
    crushedHand.name = "Pakt Zmiazdzonej Dloni";
    crushedHand.priceDescription =
        "EKWIPUNEK 6 -> 4 sloty (nadmiar wypada pod oltarzem) oraz +60% czasu "
        "przeladowania broni palnej";
    crushedHand.boonDescription =
        "Szosty Zmysl +100% zasiegu (czerwone pulsy widoczne przez sciany)";
    crushedHand.sixthSenseMultiplier = 2.00f;
    crushedHand.sixthSenseThroughWalls = true;
    crushedHand.inventorySlotsDelta = -2;
    crushedHand.pistolReloadMultiplier = 1.60f;
    catalog_.push_back(crushedHand);

    HexDeal burntVeins;
    burntVeins.id = "wypalone_zyly";
    burntVeins.name = "Pakt Wypalonych Zyl";
    burntVeins.priceDescription =
        "LATARKA GASNIE NA ZAWSZE (automatyczna echolokacja co 3 sekundy)";
    burntVeins.boonDescription =
        "Predkosc +20%, bezszelestne kroki i pelna odpornosc na potluczone szklo";
    burntVeins.moveSpeedMultiplier = 1.20f;
    burntVeins.silentSteps = true;
    burntVeins.glassImmune = true;
    burntVeins.disablesFlashlight = true;
    burntVeins.echolocationActive = true;
    catalog_.push_back(burntVeins);
}

void HexSystem::resetActiveHexes() {
    activeHexIds_.clear();
}

bool HexSystem::isHexActive(const std::string& hexId) const {
    return std::find(activeHexIds_.begin(), activeHexIds_.end(), hexId) !=
           activeHexIds_.end();
}

bool HexSystem::activateHex(const std::string& hexId) {
    if (isHexActive(hexId) || findDeal(hexId) == nullptr) {
        return false;
    }
    activeHexIds_.push_back(hexId);
    return true;
}

const HexDeal* HexSystem::findDeal(const std::string& hexId) const {
    for (const auto& deal : catalog_) {
        if (deal.id == hexId) {
            return &deal;
        }
    }
    return nullptr;
}

} // namespace hackathon
