#pragma once
#include <string>
#include <vector>

namespace korgai {

enum class UnitRole {
    Other,
    Raider,
    Assault,
    Skirmish,
    Riot,
    Artillery,
    Bomber,
    Heavy,
    AntiAir,
    Support,
    Scout,
};

struct DefInfo {
    int id = -1;
    std::string name;
    std::string lowerName;
    float costMetal = 0.0f;
    float costEnergy = 0.0f;
    float speed = 0.0f;
    bool isBuilder = false;
    bool canAttack = false;
    bool isAir = false;
    float extractsMetal = 0.0f;
    float energyMake = 0.0f;
    float energyUpkeep = 0.0f;
    float windGen = 0.0f;
    float metalMake = 0.0f;
    float radarRadius = 0.0f;
    float jammerRadius = 0.0f;
    int xsize = 4;
    int zsize = 4;
    float weaponRange = 0.0f;
    float dps = 0.0f;
    float aaDps = 0.0f;
    float aoe = 0.0f;
    float shieldRadius = 0.0f;
    float health = 0.0f;
    float buildTime = 0.0f;
    float buildSpeed = 0.0f;
    float converterCapacity = 0.0f;
    float converterRatio = 0.0f;
    float buildDistance = 0.0f;
    float minWaterDepth = 0.0f;
    float maxWaterDepth = 0.0f;
    bool canAssist = false;
    bool canResurrect = false;
    bool antiAirOnly = false;
    bool buildOptionsKnown = false;
    bool stockpileKnown = false;
    int stockpileDef = -1;
    UnitRole role = UnitRole::Other;
    bool isWaterOnly = false;
    bool isBaseBuilder = false;
    bool isAssistDrone = false;
    bool isCommander = false;
    std::vector<int> buildOptions;
};

struct UnitInfo {
    int id = -1;
    int def = -1;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool beingBuilt = false;
    bool stunned = false;
    int commands = 0;
    bool isFactory = false;
    bool isMobileBuilder = false;
    bool isConstructor = false;
    bool isExtractor = false;
    bool isEnergy = false;
    bool isCombat = false;
    bool isDefense = false;
    float health = 0.0f;
    float maxHealth = 0.0f;
    UnitRole role = UnitRole::Other;
};

struct Pending {
    int defId = -1;
    float x = 0.0f, z = 0.0f;
    int frame = 0;
    int spotIndex = -1;
    int kind = 0; // 0=mex 1=energy 2=factory 3=defense
    int builderId = -1;
    // Diagnostics: last command state observed for the assigned builder.
    int lastCmds = -1;
    int lastCmdId = 0;
    float lastCmdX = 0.0f, lastCmdZ = 0.0f;
    int lastSeenFrame = -1;
    bool loggedActive = false;
};

struct FactorySentOrder {
    int factoryId = -1;
    int defId = -1;
    int frame = 0;
};

struct FailedSite {
    int defId = -1;
    float x = 0.0f;
    float z = 0.0f;
    int untilFrame = 0;
};

struct ActiveBuildingSite {
    int defId = -1;
    float x = 0.0f, z = 0.0f;
};

struct EnemyInfo {
    int id = -1;
    int def = -1;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float power = 10.0f;
    bool isAir = false;
    float health = 0.0f;
    float maxHealth = 0.0f;
    UnitRole role = UnitRole::Other;
    bool isEconomy = false;
    bool isConstructor = false;
    bool isExtractor = false;
    bool isNuke = false;
    bool isAntiNuke = false;
    bool seenLos = true;
    bool radarOnly = false;
    mutable int waterCheckFrame = -1;
    mutable bool onWater = false;
};

} // namespace korgai
