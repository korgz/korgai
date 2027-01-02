// Offline smoke test for KorgAI: loads the compiled shared library and drives
// it with a tiny fake Recoil AI callback for a few thousand frames.
// Build & run: g++ -std=c++17 -Ithird_party/recoil tests/mock_test.cpp -ldl -o /tmp/korgai_test && /tmp/korgai_test

#include "ExternalAI/Interface/AISCommands.h"
#include "ExternalAI/Interface/AISEvents.h"
#include "ExternalAI/Interface/SSkirmishAICallback.h"

#include <dlfcn.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <chrono>
#include <thread>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

struct UnitDef {
    std::string name;
    float metal = 0, energy = 0, speed = 0;
    bool builder = false, attack = false;
    float extracts = 0, energyMake = 0, wind = 0, upkeep = 0, range = 0, radar = 0;
    std::vector<int> builds;
    float health = 100.0f;
    bool air = false;
    bool assist = false;
    float buildDistance = 0.0f;
    float metalMake = 0.0f;
    float buildSpeed = 0.0f;
    float jammerRadius = 0.0f;
    float minWater = 0.0f;
    float maxWater = 0.0f;
    bool resurrect = false;
    int xsize = 4, zsize = 4;
    float shieldRadius = 0.0f;
};

struct Unit {
    int id = 0;
    int def = 0;
    float x = 0, y = 0, z = 0;
    bool beingBuilt = false;
    int busyUntil = -1;
    float health = 0.0f;
    float maxHealth = 0.0f;
    int team = 1;
    int guardTarget = -1;
    int stockpile = 0;
    int stockpileQueued = 0;
};

struct Feature {
    int id = 0;
    int def = 0;
    float x = 0.0f, z = 0.0f;
    bool reclaimable = false;
    float metal = 0.0f;
    float reclaimLeft = 0.0f;
    int resurrectDef = -1;
};

struct Order {
    int unit;
    int def;
    float x, z;
    bool factory;
    int finishFrame;
};

struct World {
    int frame = 0;
    std::map<int, UnitDef> defs;
    std::map<int, Unit> units;
    std::map<int, Unit> allyUnits;
    std::map<int, Unit> enemyUnits;
    std::map<int, Unit> neutralUnits;
    bool spawnNeutralFrames = false;
    int labOrders = 0;
    std::vector<Order> orders;
    std::vector<std::pair<int, int>> factoryQueue; // (factory unit id, def id)
    std::map<int, int> factoryFinish;
    int nextUnitId = 100;
    float mapW = 1600.0f, mapH = 1200.0f;
    float home[3] = {200.0f, 10.0f, 200.0f};
    std::vector<float> spots = {260.0f, 50.0f, 240.0f, 420.0f, 50.0f, 360.0f, 520.0f, 50.0f, 520.0f, 1450.0f, 50.0f, 1000.0f};
    float metalIncome = 4.0f, energyIncome = 30.0f;
    float metalCurrent = 800.0f, energyCurrent = 900.0f;
    std::map<int, int> buildingOrdersByDef;
    std::vector<int> buildingOrderSequence;
    std::vector<int> factoryOrderSequence;
    int maxConcurrentExpensive = 0;
    int factoryBuildFrames = 90;
    float minWind = 4.0f, maxWind = 10.0f; // average 7 -> solar preferred
    int humanTeam = -1;
    float humanAvoidX = -1.0f, humanAvoidZ = -1.0f;
    int ordersNearHuman = 0;
    bool pondOnly = false;
    bool islandMode = false;
    bool spawnOwnFrames = false;
    int buildFrames = 90;
    std::map<int, int> buildFramesByDef;
    std::map<int, int> buildOrdersByDef;
    float ownFrameDX = 0.0f, ownFrameDZ = 0.0f;
    int teamCount = 1;
    float allyTeamMetalCurrent = 900.0f, allyTeamEnergyCurrent = 900.0f;
    int shareOrders = 0;
    float hillX = 0.0f, hillZ = 0.0f, hillR = 0.0f, hillH = 0.0f;
    int hillOrders = 0;
    float cliffX = -1.0f, cliffLow = 50.0f, cliffHigh = 260.0f;
    float pondX = 1200.0f, pondZ = 700.0f, pondR = 150.0f;
    float maxFightDist = 0.0f;
    int rejectBuildDefOnce = -1;
    int rejectedConsumed = 0;
    int rejectBuildDefAlways = -1;
    int rejectedAlways = 0;
    int myTeam = 1;
    int buildOrders = 0, fightOrders = 0, chatCount = 0, badCommands = 0, reclaimOrders = 0;
    int fightBusyFrames = 300;
    int attackUnitOrders = 0;
    std::map<int, int> attackTargetCounts;
    std::map<int, std::pair<float, float>> attackAreaTargets;
    std::map<int, std::pair<float, float>> fightTargets;
    std::map<int, int> repairTargets;
    std::map<int, std::vector<std::pair<int, int>>> factoryOrdersByFactory;
    std::vector<std::pair<float, float>> resurrectTargets;
    int badWaypointOrders = 0;
    int unsnappedOrders = 0, deniedMexOrders = 0;
    float blockedMexX = -1.0f, blockedMexZ = -1.0f;
    int mexOrdersAtBlockedSpot = 0;
    int guardOrders = 0, repairOrders = 0, moveOrders = 0, stopOrders = 0;
    std::map<int, std::pair<float, float>> moveTargets;
    int resurrectOrders = 0, stockpileOrders = 0, launchOrders = 0, specialBuildOrders = 0;
    std::map<int, Feature> features;
    std::map<std::string, std::string> options;
    bool hasWater = false;
    float waterStartX = 900.0f;
    bool useVisionMaps = false;
    int visionLosValue = 0, visionRadarValue = 0;
    int slowTickDelayMs = 0;
    std::string logText;
};

World g;

float lastLogFloat(const std::string& key) {
    size_t pos = g.logText.rfind(key);
    if (pos == std::string::npos) return -1.0f;
    pos += key.size();
    char* end = nullptr;
    float v = std::strtof(g.logText.c_str() + pos, &end);
    return (end == g.logText.c_str() + pos) ? -1.0f : v;
}

float minLogFloat(const std::string& key) {
    float best = 1e30f;
    size_t pos = 0;
    while ((pos = g.logText.find(key, pos)) != std::string::npos) {
        pos += key.size();
        char* end = nullptr;
        float v = std::strtof(g.logText.c_str() + pos, &end);
        if (end != g.logText.c_str() + pos) best = std::min(best, v);
    }
    return best < 1e29f ? best : -1.0f;
}

float maxLogFloat(const std::string& key) {
    float best = -1e30f;
    size_t pos = 0;
    while ((pos = g.logText.find(key, pos)) != std::string::npos) {
        pos += key.size();
        char* end = nullptr;
        float v = std::strtof(g.logText.c_str() + pos, &end);
        if (end != g.logText.c_str() + pos) best = std::max(best, v);
    }
    return best > -1e29f ? best : -1.0f;
}

float worldElevation(float x, float z) {
    if (g.cliffX >= 0.0f)
        return (x > g.cliffX) ? g.cliffHigh : g.cliffLow;
    if (g.hillR > 0.0f) {
        float dx = x - g.hillX, dz = z - g.hillZ;
        float d = std::sqrt(dx * dx + dz * dz);
        if (d < g.hillR) return 50.0f + g.hillH * (1.0f - d / g.hillR);
    }
    if (g.islandMode) {
        if (x > 700.0f && x < 1900.0f) return -50.0f;
        return 50.0f;
    }
    if (g.hasWater) {
        if (g.pondOnly) {
            float dx = x - g.pondX, dz = z - g.pondZ;
            return (dx * dx + dz * dz <= g.pondR * g.pondR) ? -50.0f : 50.0f;
        }
        if (x > g.waterStartX) return -50.0f;
    }
    return 50.0f;
}

int fakeGame_getMyTeam(int) { return g.myTeam; }
int fakeSkirmishAI_getTeamId(int) { return 1; }
int fakeGetResourceByName(int, const char* name) {
    if (std::strcmp(name, "Metal") == 0) return 0;
    if (std::strcmp(name, "Energy") == 0) return 1;
    return -1;
}
void fakeLog(int, const char* msg) {
    std::printf("  [log] %s\n", msg);
    if (msg) { g.logText += msg; g.logText += "\n"; }
}

Unit* findAnyUnit(int id) {
    auto it = g.units.find(id);
    if (it != g.units.end()) return &it->second;
    auto ait = g.allyUnits.find(id);
    if (ait != g.allyUnits.end()) return &ait->second;
    auto eit = g.enemyUnits.find(id);
    if (eit != g.enemyUnits.end()) return &eit->second;
    auto nit = g.neutralUnits.find(id);
    return nit == g.neutralUnits.end() ? nullptr : &nit->second;
}

int fakeUnitGetTeam(int, int id) {
    Unit* u = findAnyUnit(id);
    return u ? u->team : -1;
}

bool isMexDefName(const std::string& n) {
    return n == "armmex" || n == "armmoho" || n == "cormex" || n == "cormoho" ||
           n == "legmex" || n == "legmoho";
}
bool isCortexMexModel(const std::string& n) {
    return n == "cormex" || n == "cormoho";
}

int fakeEngineHandleCommand(int, int, int, int topic, void* data) {
    if (topic == COMMAND_SEND_RESOURCES) {
        g.shareOrders++;
        return 0;
    }
    if (topic == COMMAND_SEND_TEXT_MESSAGE) {
        auto* c = static_cast<SSendTextMessageCommand*>(data);
        std::printf("  [chat] %s\n", c->text ? c->text : "");
        g.chatCount++;
        return 0;
    }
    if (topic == COMMAND_UNIT_BUILD) {
        auto* c = static_cast<SBuildUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end()) { g.badCommands++; return -1; }
        if (!c->buildPos_posF3 && c->toBuildUnitDefId != 0) {
            // Factory order; allowed.
        } else if (uit->second.def == 34 || uit->second.def == 35 || uit->second.def == 43) {
            // Base builder pad / assist drones / resurrection bots have empty
            // build lists and must never be given construction orders.
            g.specialBuildOrders++;
        }
        if (!g.defs.count(c->toBuildUnitDefId)) { g.badCommands++; return -1; }
        if (c->buildPos_posF3) {
            const std::string& bn = g.defs[c->toBuildUnitDefId].name;
            float bx = c->buildPos_posF3[0], bz = c->buildPos_posF3[2];
            if (g.hillR > 0.0f && worldElevation(bx, bz) > 60.0f) g.hillOrders++;
            if (bn == "armmex" && g.blockedMexX >= 0.0f) {
                float dx = bx - g.blockedMexX, dz = bz - g.blockedMexZ;
                if (dx * dx + dz * dz < 120.0f * 120.0f) g.mexOrdersAtBlockedSpot++;
            }
            if (g.humanAvoidX >= 0.0f) {
                float dx = bx - g.humanAvoidX, dz = bz - g.humanAvoidZ;
                if (dx * dx + dz * dz < 500.0f * 500.0f) g.ordersNearHuman++;
            }
            if (isMexDefName(bn)) {
                // Mimic BAR's Deny Invalid Mex Orders gadget: a new/upgrade
                // mex order is accepted only at the exact base position of any
                // existing allied mex on that spot (not its shifted model midPos).
                auto deniedByExisting = [&](const std::map<int, Unit>& mp) {
                    for (const auto& kv : mp) {
                        const Unit& u = kv.second;
                        auto dit = g.defs.find(u.def);
                        if (dit == g.defs.end() || !isMexDefName(dit->second.name)) continue;
                        float dx = u.x - bx, dz = u.z - bz;
                        if (dx * dx + dz * dz > 180.0f * 180.0f) continue;
                        if (std::fabs(u.x - bx) > 0.01f || std::fabs(u.z - bz) > 0.01f)
                            return true;
                    }
                    return false;
                };
                if (deniedByExisting(g.units) || deniedByExisting(g.allyUnits)) {
                    g.deniedMexOrders++;
                    g.buildOrders++;
                    return 0; // silent gadget rejection
                }
            }
        }
        if (c->toBuildUnitDefId == g.rejectBuildDefAlways) {
            // Simulate a placement that is rejected every single time.
            g.rejectedAlways++;
            g.buildOrders++;
            return 0;
        }
        if (c->toBuildUnitDefId == g.rejectBuildDefOnce && !g.rejectedConsumed) {
            // Simulate engine silently rejecting a placement while still
            // acknowledging the AI command.
            g.rejectedConsumed = 1;
            g.buildOrders++;
            return 0;
        }
        bool factory = c->buildPos_posF3 == nullptr;
        if (!factory) {
            // A non-shift build order replaces the builder's previous command.
            // Drop any uncompleted order for this builder to mirror Recoil;
            // this catches AI bugs that overwrite solar/factory with mex/converter.
            for (auto it = g.orders.begin(); it != g.orders.end();) {
                if (it->unit == c->unitId && !it->factory) it = g.orders.erase(it);
                else ++it;
            }
            uit->second.busyUntil = -1;
            uit->second.guardTarget = -1;
        } else {
            uit->second.guardTarget = -1;
        }
        float x = factory ? uit->second.x : c->buildPos_posF3[0];
        float z = factory ? uit->second.z : c->buildPos_posF3[2];
        if (!factory) {
            // Every mock def uses the default even 4x4 footprint: engine
            // Pos2BuildPos snaps these to multiples of 16. Verify KorgAI sends
            // pre-snapped positions so BAR's build-command gadgets don't rewrite
            // the command mid-build.
            if (std::fmod(x, 16.0f) != 0.0f || std::fmod(z, 16.0f) != 0.0f) g.unsnappedOrders++;
        }
        if (!factory) {
            int dur = g.buildFrames;
            auto bfit = g.buildFramesByDef.find(c->toBuildUnitDefId);
            if (bfit != g.buildFramesByDef.end()) dur = bfit->second;
            bool resumed = false;
            if (g.spawnOwnFrames) {
                // Another builder issuing a build order at an existing unfinished
                // site resumes/assists the same nanoframe; do not duplicate it.
                for (auto& o : g.orders) {
                    if (o.unit == c->unitId || o.def != c->toBuildUnitDefId ||
                        std::fabs(o.x - x) > 1.0f || std::fabs(o.z - z) > 1.0f ||
                        g.frame >= o.finishFrame)
                        continue;
                    o.unit = c->unitId; // helper now owns progress on this frame
                    uit->second.busyUntil = std::max(uit->second.busyUntil, o.finishFrame);
                    uit->second.x = x;
                    uit->second.z = z;
                    resumed = true;
                    break;
                }
            }
            if (!resumed) {
                Order o{c->unitId, c->toBuildUnitDefId, x, z, false, g.frame + dur};
                g.orders.push_back(o);
                uit->second.busyUntil = g.frame + dur;
                if (g.spawnOwnFrames) {
                    // Position the builder at the work site like a real constructor.
                    uit->second.x = x;
                    uit->second.z = z;
                    Unit nf;
                    nf.id = g.nextUnitId++;
                    nf.def = c->toBuildUnitDefId;
                    nf.x = x + g.ownFrameDX; nf.z = z + g.ownFrameDZ;
                    nf.beingBuilt = true;
                    nf.team = 1;
                    nf.maxHealth = g.defs[nf.def].health;
                    nf.health = nf.maxHealth;
                    g.units[nf.id] = nf;
                }
            }
            {
                int activeExp = 0;
                for (const auto& o : g.orders) {
                    if (o.factory || g.frame >= o.finishFrame) continue;
                    auto od = g.defs.find(o.def);
                    if (od != g.defs.end() && od->second.metal > 110.0f) activeExp++;
                }
                g.maxConcurrentExpensive = std::max(g.maxConcurrentExpensive, activeExp);
            }
            if (g.spawnNeutralFrames) {
                Unit nf;
                nf.id = g.nextUnitId++;
                nf.def = c->toBuildUnitDefId;
                nf.x = x + g.ownFrameDX; nf.z = z + g.ownFrameDZ;
                nf.beingBuilt = true;
                nf.team = 1;
                g.neutralUnits[nf.id] = nf;
            }
        } else {
            // Factory production is handled through factoryQueue only; it does
            // not also create a ground-builder Order.
            g.factoryQueue.push_back({c->unitId, c->toBuildUnitDefId});
            g.factoryOrdersByFactory[c->unitId].push_back({c->toBuildUnitDefId, g.frame});
            if (g.factoryQueue.size() == 1) g.factoryFinish[c->unitId] = g.frame + g.factoryBuildFrames;
        }
        if (c->toBuildUnitDefId == 3) g.labOrders++;
        g.buildOrdersByDef[c->toBuildUnitDefId]++;
        if (!factory) {
            g.buildingOrdersByDef[c->toBuildUnitDefId]++;
            g.buildingOrderSequence.push_back(c->toBuildUnitDefId);
        } else {
            g.factoryOrderSequence.push_back(c->toBuildUnitDefId);
        }
        g.buildOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_RECLAIM_UNIT) {
        auto* c = static_cast<SReclaimUnitUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end() || g.units.find(c->toReclaimUnitId) == g.units.end()) {
            g.badCommands++; return -1;
        }
        uit->second.busyUntil = g.frame + 90;
        g.reclaimOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_RECLAIM_FEATURE) {
        auto* c = static_cast<SReclaimFeatureUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end() || g.features.find(c->toReclaimFeatureId) == g.features.end()) {
            g.badCommands++; return -1;
        }
        uit->second.busyUntil = g.frame + 60;
        uit->second.guardTarget = -1;
        g.reclaimOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_REPAIR) {
        auto* c = static_cast<SRepairUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        Unit* target = findAnyUnit(c->toRepairUnitId);
        if (uit == g.units.end() || target == nullptr) { g.badCommands++; return -1; }
        uit->second.busyUntil = g.frame + 30;
        uit->second.guardTarget = -1;
        g.repairTargets[uit->second.id] = c->toRepairUnitId;
        g.repairOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_GUARD) {
        auto* c = static_cast<SGuardUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        Unit* target = findAnyUnit(c->toGuardUnitId);
        if (uit == g.units.end() || target == nullptr) { g.badCommands++; return -1; }
        uit->second.guardTarget = c->toGuardUnitId;
        uit->second.busyUntil = -1;
        g.guardOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_RESURRECT_AREA) {
        auto* c = static_cast<SResurrectAreaUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end()) { g.badCommands++; return -1; }
        uit->second.busyUntil = g.frame + 60;
        uit->second.guardTarget = -1;
        if (c->pos_posF3)
            g.resurrectTargets.push_back({c->pos_posF3[0], c->pos_posF3[2]});
        g.resurrectOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_STOCKPILE) {
        auto* c = static_cast<SStockpileUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end()) { g.badCommands++; return -1; }
        int add = (c->options & UNIT_COMMAND_OPTION_SHIFT_KEY) ? 5 : 1;
        uit->second.stockpile = std::min(20, uit->second.stockpile + add);
        g.stockpileOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_ATTACK_AREA) {
        auto* c = static_cast<SAttackAreaUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end() || c->toAttackPos_posF3 == nullptr) { g.badCommands++; return -1; }
        uit->second.busyUntil = g.frame + 120;
        g.attackAreaTargets[c->unitId] = {c->toAttackPos_posF3[0], c->toAttackPos_posF3[2]};
        if (uit->second.def == 37 && uit->second.stockpile > 0) {
            uit->second.stockpile--;
            g.launchOrders++;
        }
        return 0;
    }
    if (topic == COMMAND_UNIT_STOP) {
        auto* c = static_cast<SStopUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end()) { g.badCommands++; return -1; }
        for (auto it = g.factoryQueue.begin(); it != g.factoryQueue.end();) {
            if (it->first == c->unitId) it = g.factoryQueue.erase(it);
            else ++it;
        }
        g.factoryFinish.erase(c->unitId);
        uit->second.guardTarget = -1;
        uit->second.busyUntil = -1;
        g.stopOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_MOVE) {
        auto* c = static_cast<SMoveUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end()) { g.badCommands++; return -1; }
        if (c->toPos_posF3) {
            g.moveTargets[c->unitId] = {c->toPos_posF3[0], c->toPos_posF3[2]};
        }
        uit->second.guardTarget = -1;
        uit->second.busyUntil = g.frame + 60;
        g.moveOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_ATTACK) {
        auto* c = static_cast<SAttackUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end() || findAnyUnit(c->toAttackUnitId) == nullptr) {
            g.badCommands++; return -1;
        }
        uit->second.busyUntil = g.frame + 300;
        g.fightOrders++;
        g.attackUnitOrders++;
        g.attackTargetCounts[c->toAttackUnitId]++;
        return 0;
    }
    if (topic == COMMAND_UNIT_FIGHT) {
        auto* c = static_cast<SFightUnitCommand*>(data);
        auto uit = g.units.find(c->unitId);
        if (uit == g.units.end()) { g.badCommands++; return -1; }
        if (c->toPos_posF3) {
            g.fightTargets[uit->second.id] = {c->toPos_posF3[0], c->toPos_posF3[2]};
            float dx = uit->second.x - c->toPos_posF3[0];
            float dz = uit->second.z - c->toPos_posF3[2];
            float d = std::sqrt(dx * dx + dz * dz);
            if (d > g.maxFightDist) g.maxFightDist = d;
            float th = worldElevation(c->toPos_posF3[0], c->toPos_posF3[2]);
            if (th < 2.0f || (g.hillR > 0.0f && th > 60.0f)) g.badWaypointOrders++;
        }
        uit->second.busyUntil = g.frame + g.fightBusyFrames;
        g.fightOrders++;
        return 0;
    }
    if (topic == COMMAND_UNIT_ATTACK || topic == COMMAND_UNIT_ATTACK_AREA) {
        g.fightOrders++;
        return 0;
    }
    std::printf("  [warn] unhandled command topic %d\n", topic);
    return 0;
}

void advanceWorld() {
    // Finish builder tasks.
    for (auto& kv : g.units) {
        Unit& u = kv.second;
        if (u.busyUntil >= 0 && g.frame >= u.busyUntil) u.busyUntil = -1;
    }
    for (auto it = g.orders.begin(); it != g.orders.end();) {
        if (g.frame >= it->finishFrame) {
            if (g.spawnNeutralFrames) {
                for (auto nit = g.neutralUnits.begin(); nit != g.neutralUnits.end(); ) {
                    if (nit->second.def == it->def &&
                        std::fabs(nit->second.x - it->x) < 1.0f &&
                        std::fabs(nit->second.z - it->z) < 1.0f)
                        nit = g.neutralUnits.erase(nit);
                    else ++nit;
                }
            }
            if (g.spawnOwnFrames) {
                for (auto uit = g.units.begin(); uit != g.units.end(); ) {
                    if (uit->second.beingBuilt && uit->second.def == it->def &&
                        std::fabs(uit->second.x - (it->x + g.ownFrameDX)) < 1.0f &&
                        std::fabs(uit->second.z - (it->z + g.ownFrameDZ)) < 1.0f)
                        uit = g.units.erase(uit);
                    else ++uit;
                }
            }
            Unit nu;
            nu.id = g.nextUnitId++;
            nu.def = it->def;
            nu.x = it->x + (g.spawnOwnFrames ? g.ownFrameDX : 0.0f);
            nu.z = it->z + (g.spawnOwnFrames ? g.ownFrameDZ : 0.0f);
            nu.maxHealth = g.defs[nu.def].health;
            nu.health = nu.maxHealth;
            if (nu.def == 29) {
                for (auto uit = g.units.begin(); uit != g.units.end(); ) {
                    if (uit->second.def == 2 &&
                        std::fabs(uit->second.x - nu.x) < 60.0f &&
                        std::fabs(uit->second.z - nu.z) < 60.0f) {
                        uit = g.units.erase(uit);
                    } else ++uit;
                }
            }
            if (nu.def == 45) {
                for (auto uit = g.units.begin(); uit != g.units.end(); ) {
                    if (uit->second.def == 8 &&
                        std::fabs(uit->second.x - nu.x) < 60.0f &&
                        std::fabs(uit->second.z - nu.z) < 60.0f) {
                        uit = g.units.erase(uit);
                    } else ++uit;
                }
            }
            g.units[nu.id] = nu;
            it = g.orders.erase(it);
        } else ++it;
    }
    // Finish factory queues independently per factory (a queued unit takes
    // 90 frames from the head of its own factory's queue).
    for (auto it = g.factoryQueue.begin(); it != g.factoryQueue.end();) {
        int factory = it->first;
        auto fit = g.factoryFinish.find(factory);
        if (fit == g.factoryFinish.end()) {
            g.factoryFinish[factory] = g.frame + g.factoryBuildFrames;
            ++it;
        } else if (g.frame >= fit->second) {
            Unit nu;
            nu.id = g.nextUnitId++;
            nu.def = it->second;
            auto f = g.units.find(factory);
            nu.x = (f != g.units.end() ? f->second.x : 0) + 32;
            nu.z = (f != g.units.end() ? f->second.z : 0) + 32;
            nu.maxHealth = g.defs[nu.def].health;
            nu.health = nu.maxHealth;
            g.units[nu.id] = nu;
            it = g.factoryQueue.erase(it);
            g.factoryFinish.erase(factory);
        } else ++it;
    }
}

float fakeMapElevation(int, float x, float z) { return worldElevation(x, z); }
float fakeMapMinWind(int) { return g.minWind; }
float fakeMapMaxWind(int) { return g.maxWind; }
float fakeMapCurWind(int) { return (g.minWind + g.maxWind) * 0.5f; }
bool fakeTeamHasAI(int, int teamId) { return teamId != g.humanTeam; }
void fakeMapStartPos(int, float* out) { out[0] = g.home[0]; out[1] = g.home[1]; out[2] = g.home[2]; }
bool fakePossibleBuild(int, int defId, float* pos, int) {
    if (!pos || pos[0] <= 0.0f || pos[2] <= 0.0f) return false;
    float h = worldElevation(pos[0], pos[2]);
    auto it = g.defs.find(defId);
    if (it != g.defs.end()) {
        if (it->second.minWater > 0.5f) return -h >= it->second.minWater;
        if (h < -it->second.maxWater) return false;
    }
    return true;
}
int fakeMapWidth(int) { return int(g.mapW / 8.0f); }
int fakeMapHeight(int) { return int(g.mapH / 8.0f); }
int fakeModMipLevel(int) { return 0; }
int fakeMapLosMap(int, int* out, int max) {
    if (!g.useVisionMaps) return 0;
    int n = int(g.mapW / 8.0f) * int(g.mapH / 8.0f);
    if (!out) return n;
    int c = std::min(n, max);
    for (int i = 0; i < c; ++i) out[i] = g.visionLosValue;
    return c;
}
int fakeMapRadarMap(int, int* out, int max) {
    if (!g.useVisionMaps) return 0;
    int n = int(g.mapW / 8.0f) * int(g.mapH / 8.0f);
    if (!out) return n;
    int c = std::min(n, max);
    for (int i = 0; i < c; ++i) out[i] = g.visionRadarValue;
    return c;
}
int fakeResourceSpots(int, int res, float* out, int max) {
    if (res != 0) return 0;
    int n = int(g.spots.size());
    if (out) {
        int c = std::min(n, max);
        std::memcpy(out, g.spots.data(), sizeof(float) * c);
        return c;
    }
    return n;
}

int fakeGetUnitDefs(int, int* out, int max) {
    int n = int(g.defs.size());
    if (!out) return n;
    int i = 0;
    for (auto& kv : g.defs) if (i < max) out[i++] = kv.first;
    return i;
}
const char* fakeDefName(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? "unknown" : it->second.name.c_str();
}
float fakeDefCost(int, int id, int res) {
    auto it = g.defs.find(id);
    if (it == g.defs.end()) return 0;
    return res == 0 ? it->second.metal : (res == 1 ? it->second.energy : 0);
}
float fakeDefSpeed(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0 : it->second.speed;
}
bool fakeDefIsBuilder(int, int id) {
    auto it = g.defs.find(id);
    return it != g.defs.end() && it->second.builder;
}
bool fakeDefCanAttack(int, int id) {
    auto it = g.defs.find(id);
    return it != g.defs.end() && it->second.attack;
}
float fakeDefExtracts(int, int id, int res) {
    auto it = g.defs.find(id);
    return (res == 0 && it != g.defs.end()) ? it->second.extracts : 0;
}
float fakeDefMakes(int, int id, int res) {
    auto it = g.defs.find(id);
    return (res == 1 && it != g.defs.end()) ? it->second.energyMake : 0;
}
float fakeDefWind(int, int id, int res) {
    auto it = g.defs.find(id);
    return (res == 1 && it != g.defs.end()) ? it->second.wind : 0;
}
float fakeDefUpkeep(int, int id, int res) {
    auto it = g.defs.find(id);
    return (res == 1 && it != g.defs.end()) ? it->second.upkeep : 0;
}
float fakeDefMaxRange(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0 : it->second.range;
}
int fakeDefRadar(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0 : int(it->second.radar);
}
int fakeDefBuilds(int, int id, int* out, int max) {
    auto it = g.defs.find(id);
    if (it == g.defs.end()) return 0;
    int n = int(it->second.builds.size());
    if (!out) return n;
    int c = std::min(n, max);
    for (int i = 0; i < c; i++) out[i] = it->second.builds[i];
    return c;
}
float fakeDefHealth(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0.0f : it->second.health;
}
bool fakeDefAir(int, int id) {
    auto it = g.defs.find(id);
    return it != g.defs.end() && it->second.air;
}
int fakeDefShieldDef(int, int id) {
    auto it = g.defs.find(id);
    return (it != g.defs.end() && it->second.shieldRadius > 1.0f) ? 700 + id : -1;
}
bool fakeWeaponIsShield(int, int wd) { return wd >= 700; }
float fakeWeaponShieldRadius(int, int wd) {
    auto it = g.defs.find(wd - 700);
    return (wd >= 700 && it != g.defs.end()) ? it->second.shieldRadius : 0.0f;
}
bool fakeDefAssist(int, int id) {
    auto it = g.defs.find(id);
    return it != g.defs.end() && it->second.assist;
}
float fakeDefBuildDistance(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0.0f : it->second.buildDistance;
}
int fakeDefXSize(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 4 : it->second.xsize;
}
int fakeDefZSize(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 4 : it->second.zsize;
}
float fakeDefMakesResource(int, int id, int res) {
    auto it = g.defs.find(id);
    return (res == 0 && it != g.defs.end()) ? it->second.metalMake : 0.0f;
}
int fakeDefJammer(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0 : int(it->second.jammerRadius);
}
float fakeDefMinWater(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0.0f : it->second.minWater;
}
float fakeDefMaxWater(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0.0f : it->second.maxWater;
}
bool fakeDefResurrect(int, int id) {
    auto it = g.defs.find(id);
    return it != g.defs.end() && it->second.resurrect;
}
float fakeDefBuildSpeed(int, int id) {
    auto it = g.defs.find(id);
    return it == g.defs.end() ? 0.0f : it->second.buildSpeed;
}

int fakeGetFriendlyUnits(int, int* out, int max) {
    if (out && g.slowTickDelayMs > 0)
        std::this_thread::sleep_for(std::chrono::milliseconds(g.slowTickDelayMs));
    int n = int(g.units.size() + g.allyUnits.size());
    if (!out) return n;
    int i = 0;
    for (auto& kv : g.allyUnits) if (i < max) out[i++] = kv.first;
    for (auto& kv : g.units) if (i < max) out[i++] = kv.first;
    return i;
}
int fakeGetEnemyUnits(int, int* out, int max) {
    int n = int(g.enemyUnits.size());
    if (!out) return n;
    int i = 0;
    for (auto& kv : g.enemyUnits) if (i < max) out[i++] = kv.first;
    return i;
}
int fakeGetNeutralUnits(int, int* out, int max) {
    int n = 0;
    for (auto& kv : g.neutralUnits) {
        if (out && n < max) out[n] = kv.first;
        n++;
        if (n >= max && out) break;
    }
    return n;
}
int fakeGetNeutralUnitsIn(int, float* pos, float radius, bool, int* out, int max) {
    int n = 0, i = 0;
    for (auto& kv : g.neutralUnits) {
        const Unit& u = kv.second;
        if (pos) {
            float dx = pos[0] - u.x, dz = pos[2] - u.z;
            if (dx * dx + dz * dz > radius * radius) continue;
        }
        n++;
        if (out && i < max) out[i++] = kv.first;
    }
    return out ? i : n;
}
int fakeUnitGetDef(int, int id) {
    Unit* u = findAnyUnit(id);
    return u ? u->def : -1;
}
void fakeUnitGetPos(int, int id, float* out) {
    Unit* u = findAnyUnit(id);
    if (!u) { out[0] = out[1] = out[2] = 0; return; }
    out[0] = u->x; out[1] = u->y; out[2] = u->z;
    // Recoil's AI Unit_getPos returns model midPos, not the Lua/base pos.
    // Cortex mex models are off-centre; this mirrors the v0.1.14 log where
    // cormex/cormoho reported positions shifted from their metal spot.
    auto dit = g.defs.find(u->def);
    if (dit != g.defs.end() && isCortexMexModel(dit->second.name)) {
        out[0] += 32.0f;
        out[2] -= 24.0f;
    }
}
float fakeUnitGetHealth(int, int id) {
    Unit* u = findAnyUnit(id);
    if (!u) return 0.0f;
    if (u->health > 0.0f) return u->health;
    auto dit = g.defs.find(u->def);
    return dit != g.defs.end() ? dit->second.health : 100.0f;
}
float fakeUnitGetMaxHealth(int, int id) {
    Unit* u = findAnyUnit(id);
    if (!u) return 0.0f;
    if (u->maxHealth > 0.0f) return u->maxHealth;
    auto dit = g.defs.find(u->def);
    return dit != g.defs.end() ? dit->second.health : 100.0f;
}
bool fakeUnitBeingBuilt(int, int id) {
    auto it = g.units.find(id);
    return it != g.units.end() && it->second.beingBuilt;
}
int fakeUnitCommands(int, int id) {
    auto it = g.units.find(id);
    if (it == g.units.end()) return 0;
    if (it->second.guardTarget >= 0) return 1;
    if (it->second.busyUntil >= 0 && g.frame < it->second.busyUntil) return 1;
    int n = 0;
    for (auto& q : g.factoryQueue) if (q.first == id) n++;
    return n;
}
int fakeUnitCurrentCommandGetId(int, int id, int idx) {
    auto it = g.units.find(id);
    if (it == g.units.end() || idx < 0) return 0;
    if (it->second.guardTarget >= 0) return idx == 0 ? 25 : 0;
    int n = 0;
    for (auto& q : g.factoryQueue) {
        if (q.first != id) continue;
        if (n == idx) return -q.second;
        n++;
    }
    if (it->second.busyUntil >= 0 && g.frame < it->second.busyUntil) {
        for (const auto& o : g.orders) {
            if (o.unit == id && g.frame < o.finishFrame) return -o.def;
        }
    }
    return 0;
}
int fakeUnitCurrentCommandGetParams(int, int id, int idx, float* params, int maxParams) {
    auto it = g.units.find(id);
    if (it == g.units.end() || idx != 0 || !params || maxParams < 1)
        return 0;
    if (it->second.guardTarget >= 0) {
        params[0] = float(it->second.guardTarget);
        return 1;
    }
    if (it->second.busyUntil >= 0 && g.frame < it->second.busyUntil) {
        for (const auto& o : g.orders) {
            if (o.unit != id || g.frame >= o.finishFrame) continue;
            if (maxParams < 3) return 0;
            params[0] = o.x; params[1] = 50.0f; params[2] = o.z;
            return 3;
        }
    }
    return 0;
}
int fakeUnitGetStockpile(int, int id) {
    auto it = g.units.find(id);
    return it == g.units.end() ? 0 : it->second.stockpile;
}
int fakeUnitGetStockpileQueued(int, int id) {
    auto it = g.units.find(id);
    return it == g.units.end() ? 0 : it->second.stockpileQueued;
}
int fakeGetFeaturesIn(int, float* pos, float radius, bool, int* out, int max) {
    int n = 0;
    for (auto& kv : g.features) {
        const Feature& f = kv.second;
        if (pos) {
            float dx = pos[0] - f.x, dz = pos[2] - f.z;
            if (dx * dx + dz * dz > radius * radius) continue;
        }
        if (out && n < max) out[n] = f.id;
        n++;
        if (n >= max && out) break;
    }
    return n;
}
int fakeFeatureGetDef(int, int id) {
    auto it = g.features.find(id);
    return it == g.features.end() ? -1 : it->second.def;
}
bool fakeFeatureDefIsReclaimable(int, int def) { return def == 1; }
float fakeFeatureReclaimLeft(int, int id) {
    auto it = g.features.find(id);
    return it == g.features.end() ? 0.0f : it->second.reclaimLeft;
}
void fakeFeaturePos(int, int id, float* out) {
    auto it = g.features.find(id);
    if (it == g.features.end()) { out[0] = out[1] = out[2] = 0.0f; return; }
    out[0] = it->second.x; out[1] = 50.0f; out[2] = it->second.z;
}
float fakeFeatureDefCost(int, int def, int res) { return (def == 1 && res == 0) ? 20.0f : 0.0f; }
int fakeFeatureGetResurrectDef(int, int id) {
    auto it = g.features.find(id);
    return it == g.features.end() ? -1 : it->second.resurrectDef;
}
const char* fakeOptionValue(int, const char* key) {
    auto it = g.options.find(key);
    return it == g.options.end() ? nullptr : it->second.c_str();
}
float fakeEcoCurrent(int, int res) { return res == 0 ? g.metalCurrent : g.energyCurrent; }
float fakeEcoIncome(int, int res) { return res == 0 ? g.metalIncome : g.energyIncome; }
float fakeEcoUsage(int, int res) { return res == 0 ? 0.0f : 10.0f; }
float fakeEcoStorage(int, int res) { return res == 0 ? 1000.0f : 1000.0f; }

int fakeGame_getTeams(int) { return g.teamCount; }
int fakeGame_getTeamAllyTeam(int, int) { return 0; }
float fakeGame_getTeamResourceCurrent(int, int teamId, int res) {
    if (teamId == g.myTeam) return res == 0 ? 800.0f : 900.0f;
    return res == 0 ? g.allyTeamMetalCurrent : g.allyTeamEnergyCurrent;
}
float fakeGame_getTeamResourceStorage(int, int, int) { return 1000.0f; }

void fillCallback(SSkirmishAICallback& cb) {
    std::memset(&cb, 0, sizeof(cb));
    cb.Engine_handleCommand = fakeEngineHandleCommand;
    cb.SkirmishAI_getTeamId = fakeSkirmishAI_getTeamId;
    cb.Log_log = fakeLog;
    cb.Game_getMyTeam = fakeGame_getMyTeam;
    cb.Game_getTeams = fakeGame_getTeams;
    cb.Game_getTeamAllyTeam = fakeGame_getTeamAllyTeam;
    cb.Game_getTeamResourceCurrent = fakeGame_getTeamResourceCurrent;
    cb.Game_getTeamResourceStorage = fakeGame_getTeamResourceStorage;
    cb.getResourceByName = fakeGetResourceByName;
    cb.Economy_getCurrent = fakeEcoCurrent;
    cb.Economy_getIncome = fakeEcoIncome;
    cb.Economy_getUsage = fakeEcoUsage;
    cb.Economy_getStorage = fakeEcoStorage;
    cb.getUnitDefs = fakeGetUnitDefs;
    cb.UnitDef_getName = fakeDefName;
    cb.UnitDef_getCost = fakeDefCost;
    cb.UnitDef_getSpeed = fakeDefSpeed;
    cb.UnitDef_isBuilder = fakeDefIsBuilder;
    cb.UnitDef_isAbleToAttack = fakeDefCanAttack;
    cb.UnitDef_getExtractsResource = fakeDefExtracts;
    cb.UnitDef_getResourceMake = fakeDefMakes;
    cb.UnitDef_getWindResourceGenerator = fakeDefWind;
    cb.UnitDef_getUpkeep = fakeDefUpkeep;
    cb.UnitDef_getMaxWeaponRange = fakeDefMaxRange;
    cb.UnitDef_getRadarRadius = fakeDefRadar;
    cb.UnitDef_getBuildOptions = fakeDefBuilds;
    cb.UnitDef_getHealth = fakeDefHealth;
    cb.UnitDef_isAbleToFly = fakeDefAir;
    cb.UnitDef_getShieldDef = fakeDefShieldDef;
    cb.WeaponDef_isShield = fakeWeaponIsShield;
    cb.WeaponDef_Shield_getRadius = fakeWeaponShieldRadius;
    cb.UnitDef_isAbleToAssist = fakeDefAssist;
    cb.UnitDef_getBuildDistance = fakeDefBuildDistance;
    cb.UnitDef_getBuildSpeed = fakeDefBuildSpeed;
    cb.UnitDef_getXSize = fakeDefXSize;
    cb.UnitDef_getZSize = fakeDefZSize;
    cb.UnitDef_getMakesResource = fakeDefMakesResource;
    cb.UnitDef_getJammerRadius = fakeDefJammer;
    cb.UnitDef_getMinWaterDepth = fakeDefMinWater;
    cb.UnitDef_getMaxWaterDepth = fakeDefMaxWater;
    cb.UnitDef_isAbleToResurrect = fakeDefResurrect;
    cb.getEnemyUnitsInRadarAndLos = fakeGetEnemyUnits;
    cb.getFriendlyUnits = fakeGetFriendlyUnits;
    cb.getNeutralUnits = fakeGetNeutralUnits;
    cb.getNeutralUnitsIn = fakeGetNeutralUnitsIn;
    cb.Unit_getTeam = fakeUnitGetTeam;
    cb.Unit_getDef = fakeUnitGetDef;
    cb.Unit_getCurrentCommands = fakeUnitCommands;
    cb.Unit_CurrentCommand_getId = fakeUnitCurrentCommandGetId;
    cb.Unit_CurrentCommand_getParams = fakeUnitCurrentCommandGetParams;
    cb.Unit_getStockpile = fakeUnitGetStockpile;
    cb.Unit_getStockpileQueued = fakeUnitGetStockpileQueued;
    cb.Unit_getPos = fakeUnitGetPos;
    cb.Unit_getHealth = fakeUnitGetHealth;
    cb.Unit_getMaxHealth = fakeUnitGetMaxHealth;
    cb.Unit_isBeingBuilt = fakeUnitBeingBuilt;
    cb.Map_getStartPos = fakeMapStartPos;
    cb.Map_getWidth = fakeMapWidth;
    cb.Map_getHeight = fakeMapHeight;
    cb.Mod_getLosMipLevel = fakeModMipLevel;
    cb.Mod_getRadarMipLevel = fakeModMipLevel;
    cb.Map_getLosMap = fakeMapLosMap;
    cb.Map_getRadarMap = fakeMapRadarMap;
    cb.Map_getElevationAt = fakeMapElevation;
    cb.Map_getMinWind = fakeMapMinWind;
    cb.Map_getMaxWind = fakeMapMaxWind;
    cb.Map_getCurWind = fakeMapCurWind;
    cb.Team_hasAIController = fakeTeamHasAI;
    cb.Map_getResourceMapSpotsPositions = fakeResourceSpots;
    cb.Map_isPossibleToBuildAt = fakePossibleBuild;
    cb.getFeaturesIn = fakeGetFeaturesIn;
    cb.Feature_getDef = fakeFeatureGetDef;
    cb.FeatureDef_isReclaimable = fakeFeatureDefIsReclaimable;
    cb.Feature_getReclaimLeft = fakeFeatureReclaimLeft;
    cb.Feature_getPosition = fakeFeaturePos;
    cb.FeatureDef_getContainedResource = fakeFeatureDefCost;
    cb.Feature_getResurrectDef = fakeFeatureGetResurrectDef;
    cb.SkirmishAI_OptionValues_getValueByKey = fakeOptionValue;
}

void setupDefs() {
    g.defs[1] = {"armcom", 1000, 0, 15.0f, true, true, 0, 0, 0, 0, 220, 0, {2, 3, 4, 7, 12, 13, 16, 19, 23, 24, 31, 33, 40}};
    g.defs[2] = {"armmex", 50, 500, 0, false, true, 1.0f, 0, 0, 0, 0, 0, {}};
    g.defs[3] = {"armlab", 500, 950, 0, true, true, 0, 0, 0, 0, 0, 0, {5, 6, 43, 17, 18}};
    g.defs[4] = {"armsolar", 155, 0, 0, false, true, 0, 0, 0, -20, 0, 0, {}};
    g.defs[5] = {"armck", 100, 0, 15.0f, true, true, 0, 0, 0, 0, 0, 0, {2, 3, 4, 7, 12, 13, 16, 19, 23, 24, 31, 33, 40}};
    g.defs[6] = {"armpw", 54, 0, 18.0f, false, true, 0, 0, 0, 0, 150, 0, {}};
    g.defs[7] = {"armllt", 85, 0, 0, false, true, 0, 0, 0, 0, 300, 0, {}};
    // Cheaper Cortex defs must be ignored while playing Armada.
    g.defs[8] = {"cormex", 30, 300, 0, false, true, 1.0f, 0, 0, 0, 0, 0, {}};
    g.defs[9] = {"corlab", 400, 800, 0, true, true, 0, 0, 0, 0, 0, 0, {11}};
    g.defs[10] = {"corsolar", 100, 0, 0, false, true, 0, 0, 0, -20, 0, 0, {}};
    g.defs[11] = {"corpw", 40, 0, 18.0f, false, true, 0, 0, 0, 0, 150, 0, {}};
    g.defs[12] = {"armrad", 60, 0, 0, false, true, 0, 0, 0, 0, 0, 600, {}};
    g.defs[13] = {"armalab", 2600, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {14, 39, 15, 17, 18}};
    g.defs[14] = {"armfark", 210, 0, 75.0f, true, true, 0, 0, 0, 0, 0, 0, {2, 4, 7, 31}};
    g.defs[15] = {"armfast", 200, 0, 18.0f, false, true, 0, 0, 0, 0, 300, 0, {}};
    g.defs[16] = {"armnanotc", 230, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {}};
    g.defs[16].health = 560.0f; g.defs[16].assist = true; g.defs[16].buildDistance = 400.0f;
    g.defs[17] = {"armjeth", 60, 0, 18.0f, false, true, 0, 0, 0, 0, 320, 0, {}};
    g.defs[17].health = 130.0f;
    g.defs[18] = {"armrock", 120, 0, 18.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[18].health = 180.0f;
    g.defs[19] = {"armrl", 80, 0, 0, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[19].health = 220.0f;
    g.defs[20] = {"armap", 200, 0, 40.0f, false, true, 0, 0, 0, 0, 300, 0, {}};
    g.defs[20].health = 260.0f; g.defs[20].air = true;
    g.defs[21] = {"armgant", 3200, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {22}};
    g.defs[21].health = 4000.0f;
    g.defs[22] = {"armmar", 350, 0, 12.0f, false, true, 0, 0, 0, 0, 450, 0, {}};
    g.defs[22].health = 1800.0f;
    g.defs[23] = {"armadvsol", 300, 0, 0, false, true, 0, 0, 0, -80, 0, 0, {}};
    g.defs[23].health = 300.0f;
    g.defs[24] = {"armap", 800, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {25, 26, 27, 28}};
    g.defs[24].health = 800.0f;
    g.defs[25] = {"armca", 100, 0, 20.0f, true, true, 0, 0, 0, 0, 0, 0, {24}};
    g.defs[25].health = 120.0f; g.defs[25].air = true;
    g.defs[26] = {"armfig", 90, 0, 20.0f, false, true, 0, 0, 0, 0, 400, 0, {}};
    g.defs[26].health = 130.0f; g.defs[26].air = true;
    g.defs[27] = {"armkam", 110, 0, 20.0f, false, true, 0, 0, 0, 0, 300, 0, {}};
    g.defs[27].health = 150.0f; g.defs[27].air = true;
    g.defs[28] = {"armthund", 160, 0, 15.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[28].health = 210.0f; g.defs[28].air = true;
    g.defs[29] = {"armmoho", 300, 1000, 0, false, false, 4.0f, 0, 0, 0, 0, 0, {}};
    g.defs[29].health = 300.0f;
    g.defs[30] = {"armfus", 1000, 0, 0, false, false, 0, 500.0f, 0, 0, 0, 0, {}};
    g.defs[30].health = 1200.0f;
    g.defs[31] = {"armmakr", 1, 1150, 0, false, false, 0, 0, 0, 70, 0, 0, {}};
    g.defs[31].health = 200.0f; g.defs[31].metalMake = 1.0f;
    g.defs[32] = {"armmmkr", 380, 21000, 0, false, false, 0, 0, 0, 600, 0, 0, {}};
    g.defs[32].health = 300.0f; g.defs[32].metalMake = 10.0f;
    g.defs[33] = {"armjamt", 100, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[33].health = 250.0f; g.defs[33].jammerRadius = 600.0f;
    // Commander base-builder turret and assist drone (spawned by BAR Lua gadget).
    g.defs[34] = {"armrespawn", 1, 0, 0, true, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[34].health = 500.0f; g.defs[34].assist = true; g.defs[34].buildDistance = 2000.0f;
    g.defs[35] = {"armassistdrone", 30, 0, 210.0f, true, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[35].health = 80.0f; g.defs[35].assist = true; g.defs[35].air = true;
    g.defs[35].buildDistance = 180.0f;
    // T2 strategic buildings and their armed "Exploiter" decoy extractor.
    g.defs[36] = {"armamd", 1500, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[36].health = 1200.0f;
    g.defs[37] = {"armsilo", 8100, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[37].health = 2000.0f;
    g.defs[38] = {"armbrtha", 4500, 0, 0, false, true, 0, 0, 0, 0, 4650, 0, {}};
    g.defs[38].health = 1500.0f;
    // T2 land constructor (second T2 lab builder option).
    g.defs[39] = {"armack", 430, 0, 33.0f, true, true, 0, 0, 0, 0, 0, 0, {21, 29, 30, 32, 36, 37, 38}};
    g.defs[39].health = 1000.0f;
    // Naval branch on water maps.
    g.defs[40] = {"armsy", 450, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {41, 42}};
    g.defs[40].health = 900.0f; g.defs[40].minWater = 30.0f;
    g.defs[41] = {"armsub", 150, 0, 30.0f, false, true, 0, 0, 0, 0, 400, 0, {}};
    g.defs[41].health = 300.0f; g.defs[41].minWater = 1.0f;
    g.defs[42] = {"armroy", 350, 0, 25.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[42].health = 800.0f; g.defs[42].minWater = 1.0f;
    // Resurrection bot (T1 bot lab build option).
    g.defs[43] = {"armrectr", 130, 0, 78.0f, true, true, 0, 0, 0, 0, 0, 0, {}};
    g.defs[43].health = 300.0f; g.defs[43].resurrect = true;
    // Armed T1.5 "Exploiter" mex: same extraction as T1, must not be picked as T2.
    g.defs[44] = {"armamex", 200, 0, 0, false, false, 1.0f, 0, 0, 0, 0, 0, {}};
    g.defs[44].health = 500.0f;
    // Wind generator (used when map average wind is above 7).
    g.defs[58] = {"armwin", 40, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[58].wind = 25.0f; g.defs[58].health = 196.0f;
    // Secondary medium / heavy laser tower option (anti-swarm mix).
    g.defs[59] = {"armbeamer", 190, 0, 0, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[59].health = 650.0f;
    g.defs[60] = {"comeffigylvl1", 1, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[60].health = 100.0f;
    g.defs[61] = {"armnanotct2", 840, 0, 0, true, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[61].health = 900.0f; g.defs[61].assist = true; g.defs[61].buildDistance = 500.0f;
    g.defs[39].builds.push_back(61);
    g.defs[62] = {"armflak", 820, 0, 0, false, true, 0, 0, 0, 0, 700, 0, {}};
    g.defs[62].health = 900.0f;
    g.defs[1].builds.push_back(62);
    g.defs[5].builds.push_back(62);
    g.defs[63] = {"armarad", 400, 0, 0, false, false, 0, 0, 0, 0, 0, 3500, {}};
    g.defs[63].health = 800.0f;
    g.defs[1].builds.push_back(63);
    g.defs[5].builds.push_back(63);
    // Hover plant + hover constructor for island expansion across water.
    g.defs[64] = {"armhp", 670, 0, 0, true, false, 0, 0, 0, 0, 0, 0, {65}};
    g.defs[64].health = 800.0f;
    g.defs[65] = {"armch", 190, 0, 60.0f, true, false, 0, 0, 0, 0, 0, 0, {2, 3, 4, 7, 12, 16, 19, 23}};
    g.defs[65].health = 450.0f; g.defs[65].buildDistance = 150.0f;
    g.defs[1].builds.push_back(64);
    g.defs[5].builds.push_back(64);
    // Cost-1 cosmetic attachment whose name contains "win" (regression: broad
    // substring matching previously selected this as the Arm wind generator).
    g.defs[66] = {"armpw_wings", 1, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[66].health = 1.0f;
    g.defs[1].builds.push_back(58);
    g.defs[1].builds.push_back(59);
    g.defs[5].builds.push_back(58);
    g.defs[5].builds.push_back(59);
    // Shield generator (T2 defensive building).
    g.defs[70] = {"armguard", 1200, 0, 0, false, false, 0, 0, 0, 0, 0, 350, {}};
    g.defs[70].health = 2500.0f; g.defs[70].shieldRadius = 350.0f;
    g.defs[39].builds.push_back(70);
    // T2/T3 static ground tower and heavy AA missile tower tiers.
    g.defs[71] = {"armamb", 750, 0, 0, false, true, 0, 0, 0, 0, 700, 0, {}};
    g.defs[71].health = 2200.0f;
    g.defs[72] = {"armmercury", 1600, 0, 0, false, true, 0, 0, 0, 0, 900, 0, {}};
    g.defs[72].health = 1800.0f;
    g.defs[39].builds.push_back(71);
    g.defs[39].builds.push_back(72);
    g.defs[1].builds.push_back(71);
    g.defs[1].builds.push_back(72);
    g.defs[5].builds.push_back(71);
    g.defs[5].builds.push_back(72);
    g.features[500] = {500, 1, 1300.0f, 900.0f, true, 20.0f, 1.0f, -1};
    g.features[501] = {501, 2, 460.0f, 440.0f, false, 0.0f, 1.0f, 6};
    // Representative build power for builder/plant defs.
    for (int id : {1, 48}) g.defs[id].buildSpeed = 10.0f;
    for (int id : {5, 25, 49}) g.defs[id].buildSpeed = 5.0f;
    for (int id : {39, 47}) g.defs[id].buildSpeed = 10.0f;
    for (int id : {3, 24, 51, 40, 64, 9, 70}) g.defs[id].buildSpeed = 5.0f;
    for (int id : {13, 21, 46, 55}) g.defs[id].buildSpeed = (id == 21 ? 1.0f : 15.0f);
}

void addCortexDefs() {
    g.defs[45] = {"cormoho", 300, 1000, 0, false, false, 4.0f, 0, 0, 0, 0, 0, {}};
    g.defs[45].health = 300.0f;
    g.defs[46] = {"coralab", 2200, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {47, 50}};
    g.defs[46].health = 2000.0f;
    g.defs[47] = {"corack", 430, 0, 33.0f, true, true, 0, 0, 0, 0, 0, 0, {8, 9, 10, 45, 46}};
    g.defs[47].health = 1000.0f;
    g.defs[48] = {"corcom", 1000, 0, 15.0f, true, true, 0, 0, 0, 0, 220, 0, {8, 9, 10, 46}};
    g.defs[49] = {"corck", 100, 0, 15.0f, true, true, 0, 0, 0, 0, 0, 0, {8, 9, 10, 46}};
    g.defs[50] = {"corak", 40, 0, 18.0f, false, true, 0, 0, 0, 0, 150, 0, {}};
    // Allow Cortex T1 labs to build the Cortex constructor and T2 lab.
    g.defs[9].builds = {11, 49};
}

void addVehicleDefs() {
    g.defs[51] = {"armvp", 590, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {52, 53, 54}};
    g.defs[51].health = 900.0f;
    g.defs[52] = {"armcv", 120, 0, 15.0f, true, true, 0, 0, 0, 0, 0, 0, {2, 3, 4, 7, 12, 16, 19, 23, 24, 31, 51, 55}};
    g.defs[53] = {"armflash", 120, 0, 30.0f, false, true, 0, 0, 0, 0, 180, 0, {}};
    g.defs[54] = {"armstump", 150, 0, 20.0f, false, true, 0, 0, 0, 0, 250, 0, {}};
    g.defs[55] = {"armavp", 2000, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {56, 57}};
    g.defs[55].health = 2000.0f;
    g.defs[56] = {"armacv", 450, 0, 25.0f, true, true, 0, 0, 0, 0, 0, 0, {2, 3, 4, 7, 12, 21, 29, 30, 38, 55}};
    g.defs[57] = {"armbull", 300, 0, 20.0f, false, true, 0, 0, 0, 0, 250, 0, {}};
    // Slower, costlier amphibious constructor decoy: the vehicle plant also
    // offers it with a larger build list, but the fast land armcv must be the
    // constructor chosen for early build/expansion work.
    g.defs[67] = {"armbeaver", 150, 3100, 42.0f, true, false, 0, 0, 0, 0, 0, 0,
                  {2, 3, 4, 7, 12, 16, 19, 23, 29, 30, 36, 37, 38, 40, 51, 55, 56}};
    g.defs[67].health = 1030.0f; g.defs[67].maxWater = 255.0f; g.defs[67].buildDistance = 112.0f;
    g.defs[51].builds.push_back(67);
    // The Arm commander and T1 constructor can both build vehicle plants.
    g.defs[1].builds.push_back(51);
    g.defs[1].builds.push_back(55);
    g.defs[5].builds.push_back(51);
}

void addAllyUnits() {
    // Allied team units returned by getFriendlyUnits must be ignored by KorgAI.
    Unit allyCom;
    allyCom.id = 900; allyCom.def = 1; allyCom.x = 1500.0f; allyCom.y = 50.0f; allyCom.z = 1150.0f;
    allyCom.health = 1000.0f; allyCom.maxHealth = 1000.0f; allyCom.team = 0;
    g.allyUnits[900] = allyCom;
    Unit allyMex;
    allyMex.id = 901; allyMex.def = 2; allyMex.x = 1350.0f; allyMex.y = 50.0f; allyMex.z = 1150.0f;
    allyMex.health = 100.0f; allyMex.maxHealth = 100.0f; allyMex.team = 0;
    g.allyUnits[901] = allyMex;
}

} // namespace

int main() {
    void* lib = dlopen("./dist/KorgAI/0.10.3/libSkirmishAI.so", RTLD_NOW);
    if (!lib) { std::printf("dlopen failed: %s\n", dlerror()); return 1; }
    auto pinit = reinterpret_cast<int(*)(int, const SSkirmishAICallback*)>(dlsym(lib, "init"));
    auto pevent = reinterpret_cast<int(*)(int, int, const void*)>(dlsym(lib, "handleEvent"));
    auto prelease = reinterpret_cast<int(*)(int)>(dlsym(lib, "release"));
    if (!pinit || !pevent || !prelease) { std::printf("missing exports\n"); return 1; }

    SSkirmishAICallback cb;
    fillCallback(cb);
    SReleaseEvent rel{};

    auto runFrames = [&](int aiId, int frames) {
        for (int frame = 0; frame <= frames; frame++) {
            g.frame = frame;
            advanceWorld();
            SUpdateEvent ev{frame};
            pevent(aiId, EVENT_UPDATE, &ev);
        }
    };

    // Scenario 1: normal T1 economy, no enemies, with allied-team units present.
    setupDefs();
    addAllyUnits();
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(1, &cb) != 0) { std::printf("init failed\n"); return 1; }
    SInitEvent initEvent{1, &cb, false};
    pevent(1, EVENT_INIT, &initEvent);
    runFrames(1, 3600);
    pevent(1, EVENT_RELEASE, &rel);
    prelease(1);

    int nMex = 0, nEnergy = 0, nFactory = 0, nCtor = 0, nCombat = 0, nDef = 0, nJeth = 0;
    for (auto& kv : g.units) {
        switch (kv.second.def) {
            case 2: nMex++; break;
            case 4: nEnergy++; break;
            case 3: nFactory++; break;
            case 5: nCtor++; break;
            case 6: nCombat++; break;
            case 7: nDef++; break;
            case 17: nJeth++; break;
        }
    }
    std::printf("build orders=%d fight orders=%d reclaim=%d chats=%d bad=%d\n",
                g.buildOrders, g.fightOrders, g.reclaimOrders, g.chatCount, g.badCommands);
    std::printf("units: mex=%d energy=%d factory=%d ctor=%d combat=%d defense=%d aaunit=%d\n",
                nMex, nEnergy, nFactory, nCtor, nCombat, nDef, nJeth);
    bool ownHome = g.logText.find("home=(200,200)") != std::string::npos;
    bool ok = g.buildOrders > 0 && g.reclaimOrders > 0 && g.badCommands == 0 &&
              nMex >= 1 && nEnergy >= 1 && nFactory >= 1 && nCombat >= 1 && nJeth == 0 && ownHome &&
              g.logText.find("difficulty=superior") != std::string::npos &&
              g.logText.find("diff=2") != std::string::npos;

    // Scenario 2: high income, enemy aircraft near base, damaged commander.
    // Verifies role-based AA production/static AA, nano support + guard, T2 and repair.
    // Income 260 represents the late-game economy the scaling fixes target.
    g = World{};
    setupDefs();
    addAllyUnits();
    g.metalIncome = 260.0f;
    g.energyIncome = 600.0f;
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 300.0f, 1000.0f};
    // BAR's spawn gadget gives the commander a base-builder turret and an
    // assist drone that initially guard the commander.
    g.units[40] = {40, 34, 260.0f, 50.0f, 260.0f, false, -1, 500.0f, 500.0f, 1, 10};
    g.units[41] = {41, 35, 220.0f, 50.0f, 220.0f, false, -1, 80.0f, 80.0f, 1, 10};
    Unit air;
    air.id = 5000; air.def = 20; air.x = 520.0f; air.y = 50.0f; air.z = 430.0f;
    air.maxHealth = 260.0f; air.health = 260.0f;
    g.enemyUnits[5000] = air;
    if (pinit(2, &cb) != 0) { std::printf("init2 failed\n"); return 1; }
    SInitEvent initEvent2{2, &cb, false};
    pevent(2, EVENT_INIT, &initEvent2);
    runFrames(2, 28800);
    pevent(2, EVENT_RELEASE, &rel);
    prelease(2);

    int nAAStatic = 0, nHeavyAA = 0, nAdvRadar = 0, nAAUnit = 0, nNano = 0, nAdvFac = 0, nMix = 0;
    int nGantry = 0, nT3 = 0, nAdvEnergy = 0, nAirFactory = 0, nAirUnit = 0, nAdvMex = 0, nFusion = 0;
    int nConverter = 0, nBasicConverter = 0, nAdvConverter = 0, nJammer = 0, nDefense = 0;
    int nAntinuke = 0, nNuke = 0, nLRPC = 0, nResurrect = 0, nT1Ctor = 0, nT2Ctor = 0, nExploiter = 0, nArmfark = 0, nAdvNano = 0;
    for (auto& kv : g.units) {
        switch (kv.second.def) {
            case 19: nAAStatic++; break;
            case 62: nHeavyAA++; break;
            case 63: nAdvRadar++; break;
            case 17: nAAUnit++; break;
            case 16: nNano++; break;
            case 13: nAdvFac++; break;
            case 15: case 18: nMix++; break;
            case 21: nGantry++; break;
            case 22: nT3++; break;
            case 23: nAdvEnergy++; break;
            case 24: nAirFactory++; break;
            case 26: case 27: case 28: nAirUnit++; break;
            case 29: nAdvMex++; break;
            case 30: nFusion++; break;
            case 31: nBasicConverter++; nConverter++; break;
            case 32: nAdvConverter++; nConverter++; break;
            case 33: nJammer++; break;
            case 7: nDefense++; break;
            case 36: nAntinuke++; break;
            case 37: nNuke++; break;
            case 38: nLRPC++; break;
            case 43: nResurrect++; break;
            case 61: nAdvNano++; break;
            case 5: nT1Ctor++; break;
            case 39: nT2Ctor++; break;
            case 44: nExploiter++; break;
            case 14: nArmfark++; break;
        }
    }
    // Base-builder turret and assist drone should have been released from
    // guarding the commander and reassigned to a factory once one exists.
    auto guardIsFactory = [&](int unitId) {
        auto it = g.units.find(unitId);
        if (it == g.units.end() || it->second.guardTarget < 0 || it->second.guardTarget == 10)
            return false;
        auto tit = g.units.find(it->second.guardTarget);
        if (tit == g.units.end()) return false;
        auto dit = g.defs.find(tit->second.def);
        return dit != g.defs.end() && dit->second.builder && !dit->second.builds.empty();
    };
    bool baseReassigned = guardIsFactory(40);
    bool droneReassigned = guardIsFactory(41);
    float t2LabDist = -1.0f, t2NanoDist = -1.0f;
    for (auto& a : g.units) if (a.second.def == 13) {
        float best = 1e9f, bestNano = 1e9f;
        for (auto& b : g.units) {
            float dx = a.second.x - b.second.x, dz = a.second.z - b.second.z;
            float d = std::sqrt(dx * dx + dz * dz);
            if (b.second.def == 3) best = std::min(best, d);
            if (b.second.def == 16 || b.second.def == 61) bestNano = std::min(bestNano, d);
        }
        if (t2LabDist < 0.0f || best < t2LabDist) t2LabDist = best;
        if (t2NanoDist < 0.0f || bestNano < t2NanoDist) t2NanoDist = bestNano;
    }
    // Factory exit apron: no other building should sit within ~190 elmos of
    // a manufacturing building (turret right in front of T2 lab used to block exits).
    float minFactoryOther = 1e9f;
    std::vector<int> facDefs = {3, 13, 21, 24};
    for (auto& a : g.units) {
        bool aFac = std::find(facDefs.begin(), facDefs.end(), a.second.def) != facDefs.end();
        if (!aFac) continue;
        for (auto& b : g.units) {
            if (a.first == b.first) continue;
            bool bFac = std::find(facDefs.begin(), facDefs.end(), b.second.def) != facDefs.end();
            if (bFac) continue;
            auto bd = g.defs.find(b.second.def);
            if (bd == g.defs.end() || bd->second.speed > 1.0f) continue; // only buildings
            float dx = a.second.x - b.second.x, dz = a.second.z - b.second.z;
            float d = std::sqrt(dx * dx + dz * dz);
            minFactoryOther = std::min(minFactoryOther, d);
        }
    }
    // Nano towers should gather into a compact cluster (about four mutually close).
    std::vector<std::pair<float, float>> nanoPos;
    for (auto& kv : g.units)
        if (kv.second.def == 16) nanoPos.push_back({kv.second.x, kv.second.z});
    int nanoCoverFac = 0, nanoCoverEcon = 0;
    for (auto& a : g.units) {
        if (a.second.def != 16 && a.second.def != 61) continue;
        bool fac = false, econ = false;
        for (auto& b : g.units) {
            int d = b.second.def;
            if (std::sqrt((a.second.x-b.second.x)*(a.second.x-b.second.x) +
                          (a.second.z-b.second.z)*(a.second.z-b.second.z)) > 400.0f) continue;
            if (d == 3 || d == 13 || d == 21 || d == 24 || d == 39 || d == 40) fac = true;
            if (d == 4 || d == 58 || d == 23 || d == 30 || d == 31 || d == 32) econ = true;
        }
        if (fac) nanoCoverFac++;
        if (econ) nanoCoverEcon++;
    }
    int maxNanoCluster = 0;
    for (const auto& a : nanoPos) {
        int c = 0;
        for (const auto& b : nanoPos) {
            float dx = a.first - b.first, dz = a.second - b.second;
            if (dx * dx + dz * dz < 480.0f * 480.0f) c++;
        }
        maxNanoCluster = std::max(maxNanoCluster, c);
    }
    std::printf("air scenario: build=%d fight=%d reclaim=%d guard=%d repair=%d resurrect=%d stockpile=%d launch=%d bad=%d nanoCluster=%d nanoCoverFac=%d nanoCoverEcon=%d factoryClear=%.0f t2NearLab=%.0f t2NearNano=%.0f heavyAA=%d advRadar=%d\n",
                g.buildOrders, g.fightOrders, g.reclaimOrders, g.guardOrders, g.repairOrders,
                g.resurrectOrders, g.stockpileOrders, g.launchOrders, g.badCommands, maxNanoCluster,
                nanoCoverFac, nanoCoverEcon,
                minFactoryOther, t2LabDist, t2NanoDist, nHeavyAA, nAdvRadar);
    std::printf("air units: aaStatic=%d aaUnit=%d nano=%d advNano=%d advFactory=%d mix=%d gantry=%d t3=%d advEnergy=%d airFactory=%d airUnit=%d advMex=%d fusion=%d conv=%d jam=%d def=%d anti=%d nuke=%d lrpc=%d rez=%d t1Ctor=%d t2Ctor=%d exploiter=%d baseGuard=%d droneGuard=%d\n",
                nAAStatic, nAAUnit, nNano, nAdvNano, nAdvFac, nMix, nGantry, nT3, nAdvEnergy, nAirFactory,
                nAirUnit, nAdvMex, nFusion, nConverter, nJammer, nDefense, nAntinuke, nNuke,
                nLRPC, nResurrect, nT1Ctor, nT2Ctor, nExploiter, int(baseReassigned), int(droneReassigned));
    bool ok2 = g.badCommands == 0 && g.guardOrders > 0 && g.repairOrders > 0 &&
               nAAStatic >= 1 && nHeavyAA >= 1 && nAAUnit >= 1 && nNano >= 1 && nAdvFac >= 1 && nMix >= 1 &&
               nGantry >= 1 && nT3 >= 1 && nAdvEnergy >= 1 && nAirFactory >= 1 && nAirUnit >= 1 &&
               nAdvMex >= 1 && nFusion >= 2 && nBasicConverter <= 2 &&
               nAdvConverter >= 1 && nDefense >= 2 &&
               nAntinuke >= 1 && nNuke >= 1 && nLRPC >= 1 && nResurrect >= 1 &&
               g.resurrectOrders >= 1 && g.stockpileOrders >= 1 && g.launchOrders >= 1 &&
               nT1Ctor >= 10 && nT2Ctor >= 10 && nExploiter == 0 && nArmfark == 0 &&
               g.specialBuildOrders == 0 && baseReassigned && droneReassigned &&
               nNano >= 4 && nAdvNano >= 1 && nAdvRadar >= 0 && maxNanoCluster >= 3 &&
               nanoCoverFac >= 1 && nanoCoverEcon >= 3 && minFactoryOther >= 185.0f &&
               t2LabDist >= 0.0f && t2LabDist <= 1400.0f &&
               t2NanoDist >= 0.0f && t2NanoDist <= 450.0f;
    ok = ok && ok2;

    // Scenario 3: scouting when no enemy is visible (one combat unit must move out).
    g = World{};
    setupDefs();
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    Unit scout;
    scout.id = 11; scout.def = 6; scout.x = 200.0f; scout.y = 50.0f; scout.z = 200.0f;
    scout.health = 100.0f; scout.maxHealth = 100.0f; scout.team = 1;
    g.units[11] = scout;
    if (pinit(3, &cb) != 0) { std::printf("init3 failed\n"); return 1; }
    SInitEvent initEvent3{3, &cb, false};
    pevent(3, EVENT_INIT, &initEvent3);
    runFrames(3, 420);
    pevent(3, EVENT_RELEASE, &rel);
    prelease(3);
    bool ok3 = g.fightOrders > 0 && g.maxFightDist > 800.0f && g.badCommands == 0;
    std::printf("scout scenario: fight=%d maxDist=%.0f bad=%d\n", g.fightOrders, g.maxFightDist, g.badCommands);
    ok = ok && ok3;

    // Scenario 4: raid group hunts a visible enemy extractor while main army fights enemy combat unit.
    g = World{};
    g.mapW = 6000.0f; g.mapH = 4000.0f; // enemies outside home-defence radius
    setupDefs();
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    for (int i = 0; i < 9; ++i) {
        Unit raider;
        raider.id = 20 + i; raider.def = 6;
        raider.x = 240.0f + i * 8.0f; raider.y = 50.0f; raider.z = 230.0f + i * 8.0f;
        raider.health = 100.0f; raider.maxHealth = 100.0f; raider.team = 1;
        g.units[raider.id] = raider;
    }
    Unit enemyTank;
    enemyTank.id = 5000; enemyTank.def = 6; enemyTank.x = 3000.0f; enemyTank.y = 50.0f; enemyTank.z = 2500.0f;
    enemyTank.health = 100.0f; enemyTank.maxHealth = 100.0f; enemyTank.team = 2;
    g.enemyUnits[5000] = enemyTank;
    Unit enemyMex;
    enemyMex.id = 5001; enemyMex.def = 2; enemyMex.x = 4500.0f; enemyMex.y = 50.0f; enemyMex.z = 3500.0f;
    enemyMex.health = 100.0f; enemyMex.maxHealth = 100.0f; enemyMex.team = 2;
    g.enemyUnits[5001] = enemyMex;
    if (pinit(4, &cb) != 0) { std::printf("init4 failed\n"); return 1; }
    SInitEvent initEvent4{4, &cb, false};
    pevent(4, EVENT_INIT, &initEvent4);
    runFrames(4, 150);
    pevent(4, EVENT_RELEASE, &rel);
    prelease(4);
    bool ok4 = g.fightOrders > 0 && g.maxFightDist > 1000.0f && g.badCommands == 0;
    std::printf("raid scenario: fight=%d maxDist=%.0f bad=%d\n", g.fightOrders, g.maxFightDist, g.badCommands);
    ok = ok && ok4;

    // Scenario 5: a silently rejected factory placement must be detected, cleared
    // from pending, blacklisted briefly and retried at another site quickly.
    g = World{};
    setupDefs();
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    g.rejectBuildDefOnce = 3; // armlab
    if (pinit(5, &cb) != 0) { std::printf("init5 failed\n"); return 1; }
    SInitEvent initEvent5{5, &cb, false};
    pevent(5, EVENT_INIT, &initEvent5);
    runFrames(5, 700);
    pevent(5, EVENT_RELEASE, &rel);
    prelease(5);
    int nFac5 = 0;
    for (auto& kv : g.units) if (kv.second.def == 3) nFac5++;
    bool ok5 = g.rejectedConsumed == 1 && nFac5 >= 1 && g.badCommands == 0;
    std::printf("rejected-build scenario: rejected=%d factory=%d bad=%d\n",
                g.rejectedConsumed, nFac5, g.badCommands);
    ok = ok && ok5;

    // Scenario 6: solar placement rejected forever must not starve factory.
    g = World{};
    setupDefs();
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    g.rejectBuildDefAlways = 4; // armsolar
    if (pinit(6, &cb) != 0) { std::printf("init6 failed\n"); return 1; }
    SInitEvent initEvent6{6, &cb, false};
    pevent(6, EVENT_INIT, &initEvent6);
    runFrames(6, 900);
    pevent(6, EVENT_RELEASE, &rel);
    prelease(6);
    int nFac6 = 0, nCtor6 = 0, nCombat6 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 3) nFac6++;
        if (kv.second.def == 5) nCtor6++;
        if (kv.second.def == 6) nCombat6++;
    }
    bool ok6 = g.rejectedAlways >= 1 && nFac6 >= 1 && nCtor6 + nCombat6 >= 1 &&
               g.badCommands == 0;
    std::printf("solar-rejected scenario: rejected=%d factory=%d produced=%d bad=%d\n",
                g.rejectedAlways, nFac6, nCtor6 + nCombat6, g.badCommands);
    ok = ok && ok6;
    // Scenario 7: water map must detect water, build a naval factory and ships.
    g = World{};
    setupDefs();
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.hasWater = true; g.waterStartX = 900.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(7, &cb) != 0) { std::printf("init7 failed\n"); return 1; }
    SInitEvent initEvent7{7, &cb, false};
    pevent(7, EVENT_INIT, &initEvent7);
    runFrames(7, 28800);
    pevent(7, EVENT_RELEASE, &rel);
    prelease(7);
    int nNavalFac7 = 0, nShip7 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 40) nNavalFac7++;
        if (kv.second.def == 41 || kv.second.def == 42) nShip7++;
    }
    bool ok7 = g.badCommands == 0 && nNavalFac7 >= 1 && nShip7 >= 1;
    std::printf("naval scenario: navalFactory=%d ships=%d bad=%d\n", nNavalFac7, nShip7, g.badCommands);
    ok = ok && ok7;

    // Scenario 8: lobby options are parsed.
    g = World{};
    setupDefs();
    g.options["difficulty"] = "easy"; // stale option must be ignored
    g.options["aggression"] = "aggressive";
    g.options["factorytype"] = "vehicles";
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(8, &cb) != 0) { std::printf("init8 failed\n"); return 1; }
    SInitEvent initEvent8{8, &cb, false};
    pevent(8, EVENT_INIT, &initEvent8);
    runFrames(8, 30);
    pevent(8, EVENT_RELEASE, &rel);
    prelease(8);
    bool ok8 = g.badCommands == 0 &&
               g.logText.find("difficulty=superior aggression=aggressive factorytype=vehicles") != std::string::npos &&
               g.logText.find("diff=2 aggr=2") != std::string::npos;
    std::printf("options scenario: parsed=%d bad=%d\n", int(ok8), g.badCommands);
    ok = ok && ok8;

    // Scenario 9: Cortex moho upgrade with off-centre model midPos. Unit_getPos
    // reports shifted cormex/cormoho positions; the AI must recover the metal
    // spot/base position so the mex-denier gadget accepts the upgrade order.
    g = World{};
    setupDefs();
    addCortexDefs();
    g.mapW = 6000.0f; g.mapH = 4000.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 48, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(9, &cb) != 0) { std::printf("init9 failed\n"); return 1; }
    SInitEvent initEvent9{9, &cb, false};
    pevent(9, EVENT_INIT, &initEvent9);
    runFrames(9, 13200);
    pevent(9, EVENT_RELEASE, &rel);
    prelease(9);
    int nMoho9 = 0, nMoho9Cor = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 45) nMoho9++;
        if (kv.second.def == 45 || kv.second.def == 47) nMoho9Cor++;
    }
    bool ok9 = g.badCommands == 0 && g.deniedMexOrders == 0 && nMoho9 >= 1 &&
               g.logText.find("metal spots") != std::string::npos;
    std::printf("cortex-moho scenario: moho=%d cor=%d denied=%d bad=%d\n",
                nMoho9, nMoho9Cor, g.deniedMexOrders, g.badCommands);
    ok = ok && ok9;

    // Scenario 10: factorytype=auto now prefers the bot-lab branch (T1 bot
    // lab + T2 bot lab) that produces cheap constructors and the core bot
    // army, without rolling out vehicle plants unless the option asks for it.
    g = World{};
    setupDefs();
    addVehicleDefs();
    g.mapW = 6000.0f; g.mapH = 4000.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(10, &cb) != 0) { std::printf("init10 failed\n"); return 1; }
    SInitEvent initEvent10{10, &cb, false};
    pevent(10, EVENT_INIT, &initEvent10);
    runFrames(10, 13200);
    pevent(10, EVENT_RELEASE, &rel);
    prelease(10);
    int nVp10 = 0, nAvp10 = 0, nVeh10 = 0, nLab10 = 0, nALab10 = 0;
    int nBotCtor10 = 0, nBotCombat10 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 51) nVp10++;
        if (kv.second.def == 55) nAvp10++;
        if (kv.second.def == 52 || kv.second.def == 56 || kv.second.def == 53 ||
            kv.second.def == 54 || kv.second.def == 57) nVeh10++;
        if (kv.second.def == 3) nLab10++;
        if (kv.second.def == 13) nALab10++;
        if (kv.second.def == 5) nBotCtor10++;
        if (kv.second.def == 6 || kv.second.def == 17 || kv.second.def == 18)
            nBotCombat10++;
    }
    bool ok10 = g.badCommands == 0 && nLab10 >= 1 && nALab10 >= 1 &&
                nVp10 == 0 && nAvp10 == 0 && nVeh10 == 0 &&
                nBotCtor10 >= 1 && nBotCombat10 >= 1;
    std::printf("auto-bot scenario: lab=%d alab=%d ck=%d combat=%d vp=%d avp=%d bad=%d\n",
                nLab10, nALab10, nBotCtor10, nBotCombat10, nVp10, nAvp10, g.badCommands);
    ok = ok && ok10;

    // Scenario 11: an allied-team extractor on a metal spot must prevent our
    // AI from ordering a competing mex on the same spot.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4000.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    Unit allyOnSpot;
    allyOnSpot.id = 901; allyOnSpot.def = 2;
    allyOnSpot.x = 1456.0f; allyOnSpot.y = 50.0f; allyOnSpot.z = 1008.0f;
    allyOnSpot.health = 100.0f; allyOnSpot.maxHealth = 100.0f; allyOnSpot.team = 0;
    g.allyUnits[901] = allyOnSpot;
    g.blockedMexX = 1456.0f; g.blockedMexZ = 1008.0f;
    if (pinit(11, &cb) != 0) { std::printf("init11 failed\n"); return 1; }
    SInitEvent initEvent11{11, &cb, false};
    pevent(11, EVENT_INIT, &initEvent11);
    runFrames(11, 3600);
    pevent(11, EVENT_RELEASE, &rel);
    prelease(11);
    int nOwnMex11 = 0;
    for (auto& kv : g.units) if (kv.second.def == 2 || kv.second.def == 29) nOwnMex11++;
    bool ok11 = g.badCommands == 0 && g.mexOrdersAtBlockedSpot == 0 && nOwnMex11 >= 1;
    std::printf("ally-spot scenario: ownMex=%d blockedSpotOrders=%d bad=%d\n",
                nOwnMex11, g.mexOrdersAtBlockedSpot, g.badCommands);
    ok = ok && ok11;

    // Scenario 12: high map wind (>7) must choose wind generators and pack them closely.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.minWind = 9.0f; g.maxWind = 15.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(12, &cb) != 0) { std::printf("init12 failed\n"); return 1; }
    SInitEvent initEvent12{12, &cb, false};
    pevent(12, EVENT_INIT, &initEvent12);
    runFrames(12, 3000);
    pevent(12, EVENT_RELEASE, &rel);
    prelease(12);
    int nWind12 = 0, nSolar12 = 0, windCluster = 0;
    std::vector<std::pair<float, float>> windPos;
    for (auto& kv : g.units) {
        if (kv.second.def == 58) { nWind12++; windPos.push_back({kv.second.x, kv.second.z}); }
        if (kv.second.def == 4) nSolar12++;
    }
    for (const auto& a : windPos) {
        int c = 0;
        for (const auto& b : windPos) {
            float dx = a.first - b.first, dz = a.second - b.second;
            if (dx * dx + dz * dz < 90.0f * 90.0f) c++;
        }
        windCluster = std::max(windCluster, c);
    }
    bool ok12 = g.badCommands == 0 && nWind12 >= 3 && nSolar12 <= 3 && windCluster >= 2 &&
                g.logText.find("wind=9-15 avg=12") != std::string::npos &&
                g.logText.find("energy=armwin(") != std::string::npos;
    std::printf("wind scenario: wind=%d solar=%d windCluster=%d bad=%d\n",
                nWind12, nSolar12, windCluster, g.badCommands);
    ok = ok && ok12;

    // Scenario 13: tiny pond must not qualify for a naval base.
    g = World{};
    setupDefs();
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.hasWater = true; g.pondOnly = true;
    g.pondX = 1200.0f; g.pondZ = 700.0f; g.pondR = 140.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(13, &cb) != 0) { std::printf("init13 failed\n"); return 1; }
    SInitEvent initEvent13{13, &cb, false};
    pevent(13, EVENT_INIT, &initEvent13);
    runFrames(13, 4200);
    pevent(13, EVENT_RELEASE, &rel);
    prelease(13);
    int nNavalPond = 0;
    for (auto& kv : g.units) if (kv.second.def == 40) nNavalPond++;
    bool ok13 = g.badCommands == 0 && nNavalPond == 0;
    std::printf("pond scenario: navalFactory=%d bad=%d\n", nNavalPond, g.badCommands);
    ok = ok && ok13;

    // Scenario 14: do not build inside an allied human player's base.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4000.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.humanTeam = 0;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    Unit humanBase;
    humanBase.id = 900; humanBase.def = 3; humanBase.x = 900.0f; humanBase.y = 50.0f;
    humanBase.z = 900.0f; humanBase.health = 1000.0f; humanBase.maxHealth = 1000.0f;
    humanBase.team = 0;
    g.allyUnits[900] = humanBase;
    g.humanAvoidX = 900.0f; g.humanAvoidZ = 900.0f;
    if (pinit(14, &cb) != 0) { std::printf("init14 failed\n"); return 1; }
    SInitEvent initEvent14{14, &cb, false};
    pevent(14, EVENT_INIT, &initEvent14);
    runFrames(14, 3600);
    pevent(14, EVENT_RELEASE, &rel);
    prelease(14);
    int nOwnB14 = 0;
    for (auto& kv : g.units) if (kv.second.def != 1 && kv.second.def != 100) nOwnB14++;
    bool ok14 = g.badCommands == 0 && g.ordersNearHuman == 0 && nOwnB14 >= 2;
    std::printf("human-base scenario: ordersNearHuman=%d ownUnits=%d bad=%d\n",
                g.ordersNearHuman, nOwnB14, g.badCommands);
    ok = ok && ok14;

    // Scenario 15: early build-up must fill power/extractors and the light
    // wall before optional tech. Static AA is intentionally queued after the
    // T2 transition in the fresh-log opening sequence.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 6.0f; g.energyIncome = 40.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(15, &cb) != 0) { std::printf("init15 failed\n"); return 1; }
    SInitEvent initEvent15{15, &cb, false};
    pevent(15, EVENT_INIT, &initEvent15);
    runFrames(15, 1600);
    pevent(15, EVENT_RELEASE, &rel);
    prelease(15);
    int nEarlyEnergy = 0, nEarlyMex = 0, nEarlyFac = 0, nEarlyDef = 0, nEarlyAA = 0, nEarlyNano = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 4 || kv.second.def == 58) nEarlyEnergy++;
        if (kv.second.def == 2) nEarlyMex++;
        if (kv.second.def == 3) nEarlyFac++;
        if (kv.second.def == 7) nEarlyDef++;
        if (kv.second.def == 19) nEarlyAA++;
        if (kv.second.def == 16) nEarlyNano++;
    }
    bool ok15 = g.badCommands == 0 && nEarlyEnergy >= 4 && nEarlyMex >= 2 && nEarlyFac == 1 &&
                nEarlyDef >= 1 && nEarlyNano >= 1;
    std::printf("early-eco scenario: power=%d mex=%d factory=%d def=%d aa=%d nano=%d bad=%d\n",
                nEarlyEnergy, nEarlyMex, nEarlyFac, nEarlyDef, nEarlyAA, nEarlyNano, g.badCommands);
    ok = ok && ok15;

    // Scenario 16: effigy listed before the commander must not hijack base
    // position/faction detection (effigy names also contain "com").
    g = World{};
    setupDefs();
    g.units[1] = {1, 60, 900.0f, 50.0f, 800.0f, false, -1, 100.0f, 100.0f, 1};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f, 1};
    if (pinit(16, &cb) != 0) { std::printf("init16 failed\n"); return 1; }
    SInitEvent initEvent16{16, &cb, false};
    pevent(16, EVENT_INIT, &initEvent16);
    runFrames(16, 360);
    pevent(16, EVENT_RELEASE, &rel);
    prelease(16);
    bool ok16 = g.badCommands == 0 &&
                g.logText.find("home=(200,200)") != std::string::npos &&
                g.logText.find("faction=arm") != std::string::npos;
    std::printf("commander-detect scenario: faction=%d home=%d bad=%d\n",
                int(g.logText.find("faction=arm") != std::string::npos),
                int(g.logText.find("home=(200,200)") != std::string::npos), g.badCommands);
    ok = ok && ok16;

    // Scenario 17: hidden neutral nanoframes must keep the pending task alive
    // (no duplicate lab order from a second idle builder).
    g = World{};
    setupDefs();
    g.spawnNeutralFrames = true;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f, 1};
    g.units[11] = {11, 5, 260.0f, 50.0f, 560.0f, false, -1, 300.0f, 300.0f, 1};
    if (pinit(17, &cb) != 0) { std::printf("init17 failed\n"); return 1; }
    SInitEvent initEvent17{17, &cb, false};
    pevent(17, EVENT_INIT, &initEvent17);
    runFrames(17, 700);
    pevent(17, EVENT_RELEASE, &rel);
    prelease(17);
    int nLab17 = 0;
    for (auto& kv : g.units) if (kv.second.def == 3) nLab17++;
    bool ok17 = g.badCommands == 0 && g.labOrders == 1 && nLab17 == 1;
    std::printf("nanoframe-pending scenario: labOrders=%d labs=%d bad=%d\n",
                g.labOrders, nLab17, g.badCommands);
    ok = ok && ok17;

    // Scenario 18: island metal spot across water must be taken by a hover
    // constructor while land-only builders skip it and build hover plant.
    g = World{};
    setupDefs();
    g.mapW = 3000.0f; g.mapH = 2000.0f;
    g.islandMode = true;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.spots = {260.0f, 50.0f, 240.0f, 420.0f, 50.0f, 360.0f,
               520.0f, 50.0f, 520.0f, 2500.0f, 50.0f, 1000.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(18, &cb) != 0) { std::printf("init18 failed\n"); return 1; }
    SInitEvent initEvent18{18, &cb, false};
    pevent(18, EVENT_INIT, &initEvent18);
    runFrames(18, 28800);
    pevent(18, EVENT_RELEASE, &rel);
    prelease(18);
    int nHoverFac18 = 0, nHoverCtor18 = 0, nIslandMex18 = 0, nLandSideMex18 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 64) nHoverFac18++;
        if (kv.second.def == 65) nHoverCtor18++;
        if (kv.second.def == 2 || kv.second.def == 29) {
            if (kv.second.x > 2000.0f) nIslandMex18++;
            else nLandSideMex18++;
        }
    }
    bool ok18 = g.badCommands == 0 && nHoverFac18 >= 1 && nHoverCtor18 >= 1 &&
                nIslandMex18 >= 1 && nLandSideMex18 >= 2;
    std::printf("island-expand scenario: hoverFac=%d hoverCtor=%d islandMex=%d landMex=%d bad=%d\n",
                nHoverFac18, nHoverCtor18, nIslandMex18, nLandSideMex18, g.badCommands);
    ok = ok && ok18;

    // Scenario 19: Cortex air plant against enemy aircraft must produce the
    // Cortex fighter (corveng) rather than light scouts (corfink). Regression
    // for missing Cortex aircraft role mappings in the production mix.
    g = World{};
    setupDefs();
    addCortexDefs();
    g.defs[70] = {"corap", 200, 0, 0, true, true, 0, 0, 0, 0, 0, 0, {71, 72, 73}};
    g.defs[70].health = 800.0f;
    g.defs[71] = {"corveng", 73, 0, 20.0f, false, true, 0, 0, 0, 0, 680, 0, {}};
    g.defs[71].health = 156.0f; g.defs[71].air = true;
    g.defs[72] = {"corfink", 51, 0, 20.0f, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[72].health = 100.0f; g.defs[72].air = true;
    g.defs[73] = {"corshad", 150, 0, 20.0f, false, true, 0, 0, 0, 0, 1280, 0, {}};
    g.defs[73].health = 680.0f; g.defs[73].air = true;
    g.defs[48].builds.push_back(70);
    g.defs[49].builds.push_back(70);
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 48, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    Unit enemyAir;
    enemyAir.id = 5100; enemyAir.def = 20; enemyAir.x = 520.0f; enemyAir.y = 50.0f;
    enemyAir.z = 430.0f; enemyAir.maxHealth = 260.0f; enemyAir.health = 260.0f;
    g.enemyUnits[5100] = enemyAir;
    if (pinit(19, &cb) != 0) { std::printf("init19 failed\n"); return 1; }
    SInitEvent initEvent19{19, &cb, false};
    pevent(19, EVENT_INIT, &initEvent19);
    runFrames(19, 21600);
    pevent(19, EVENT_RELEASE, &rel);
    prelease(19);
    int nCorAirFac19 = 0, nCorVeng19 = 0, nCorFink19 = 0, nCorShad19 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 70) nCorAirFac19++;
        if (kv.second.def == 71) nCorVeng19++;
        if (kv.second.def == 72) nCorFink19++;
        if (kv.second.def == 73) nCorShad19++;
    }
    bool ok19 = g.badCommands == 0 && nCorAirFac19 >= 1 && nCorVeng19 >= 1 &&
                nCorFink19 == 0;
    std::printf("cortex-air scenario: airFactory=%d corveng=%d corfink=%d corshad=%d bad=%d\n",
                nCorAirFac19, nCorVeng19, nCorFink19, nCorShad19, g.badCommands);
    ok = ok && ok19;

    // Scenario 20: economy/production scaling. High income + windy map with
    // many metal spots must produce multiple T1/T2 land factories, many wind
    // generators/converters, and claim most metal spots (beyond old caps).
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4000.0f;
    g.minWind = 8.0f; g.maxWind = 14.0f; // avg 11 -> wind preferred
    g.metalIncome = 200.0f; g.energyIncome = 1000.0f;
    g.spots.clear();
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 6; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 850.0f, 50.0f, 500.0f + r * 700.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(20, &cb) != 0) { std::printf("init20 failed\n"); return 1; }
    SInitEvent initEvent20{20, &cb, false};
    pevent(20, EVENT_INIT, &initEvent20);
    runFrames(20, 14400);
    pevent(20, EVENT_RELEASE, &rel);
    prelease(20);
    int nMex20 = 0, nT1Lab20 = 0, nT2Lab20 = 0, nWind20 = 0, nSolar20 = 0;
    int nBasicConv20 = 0, nAdvConv20 = 0, nNano20 = 0;
    int nAdvEnergy20 = 0, nFusion20 = 0, nUnits20 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 2 || kv.second.def == 29) nMex20++;
        if (kv.second.def == 3) nT1Lab20++;
        if (kv.second.def == 13) nT2Lab20++;
        if (kv.second.def == 58) nWind20++;
        if (kv.second.def == 4) nSolar20++;
        if (kv.second.def == 23) nAdvEnergy20++;
        if (kv.second.def == 30) nFusion20++;
        if (kv.second.def == 31) nBasicConv20++;
        if (kv.second.def == 32) nAdvConv20++;
        if (kv.second.def == 16 || kv.second.def == 61) nNano20++;
        auto dit = g.defs.find(kv.second.def);
        if (dit != g.defs.end() && dit->second.attack && dit->second.speed > 0.0f &&
            !dit->second.builder) nUnits20++;
    }
    // T2 power switch: basic wind/solar farms stop growing after T2 instead of
    // filling limited land; advanced solar/fusion take over growth.
    bool ok20 = g.badCommands == 0 && nMex20 >= 20 && nT1Lab20 == 1 &&
                nT2Lab20 >= 1 && nWind20 >= 4 && nWind20 <= 20 && nSolar20 <= 3 &&
                nAdvEnergy20 >= 1 && nFusion20 >= 1 && nBasicConv20 <= 2 &&
                nAdvConv20 >= 1 && nNano20 >= 4 && nUnits20 >= 40;
    std::printf("scaling scenario: mex=%d t1labs=%d t2labs=%d wind=%d solar=%d advE=%d fus=%d basicConv=%d advConv=%d nano=%d units=%d bad=%d\n",
                nMex20, nT1Lab20, nT2Lab20, nWind20, nSolar20, nAdvEnergy20, nFusion20,
                nBasicConv20, nAdvConv20, nNano20, nUnits20, g.badCommands);
    ok = ok && ok20;

    // Scenario 21: hardcoded meaningful start. By 3 minutes the AI must have
    // one land lab, radar, converter, defenses and power, but still no air
    // plant or T2 lab (air factories wait until T2 is established; T2 gate is
    // 4:30 + basics).
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(21, &cb) != 0) { std::printf("init21 failed\n"); return 1; }
    SInitEvent initEvent21{21, &cb, false};
    pevent(21, EVENT_INIT, &initEvent21);
    runFrames(21, 5400);
    pevent(21, EVENT_RELEASE, &rel);
    prelease(21);
    int nLab21 = 0, nT2Lab21 = 0, nAir21 = 0, nRadar21 = 0, nConv21 = 0;
    int nDef21 = 0, nPow21 = 0, nArmy21 = 0, nNano21 = 0, nAdvPow21 = 0, nMex21 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d == 2) nMex21++;
        if (d == 3) nLab21++;
        if (d == 13) nT2Lab21++;
        if (d == 24) nAir21++;
        if (d == 12 || d == 63) nRadar21++;
        if (d == 31 || d == 32) nConv21++;
        if (d == 7 || d == 19 || d == 62 || d == 59) nDef21++;
        if (d == 4 || d == 58) nPow21++;
        if (d == 23) nAdvPow21++;
        if (d == 16 || d == 61) nNano21++;
        auto dit = g.defs.find(d);
        if (dit != g.defs.end() && dit->second.attack && dit->second.speed > 0.0f &&
            !dit->second.builder) nArmy21++;
    }
    bool ok21 = g.badCommands == 0 && nLab21 >= 1 && nT2Lab21 == 0 &&
                nAir21 == 0 && nRadar21 >= 1 && nConv21 >= 1 && nDef21 >= 3 &&
                nPow21 >= 4 && nArmy21 >= 8 && nNano21 >= 2 && nAdvPow21 >= 1 &&
                nMex21 >= 3;
    std::printf("opening scenario: lab=%d t2=%d air=%d radar=%d conv=%d def=%d power=%d advPower=%d nano=%d mex=%d army=%d bad=%d\n",
                nLab21, nT2Lab21, nAir21, nRadar21, nConv21, nDef21, nPow21,
                nAdvPow21, nNano21, nMex21, nArmy21, g.badCommands);
    ok = ok && ok21;

    // Scenario 22: vehicle-factory early expansion. The land armcv must be
    // chosen over the amphibious armbeaver decoy; dedicated extractor workers
    // plus the role split must claim many spots on a 20-spot map quickly.
    g = World{};
    setupDefs();
    addVehicleDefs();
    g.options["factorytype"] = "vehicles";
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 70.0f; g.energyIncome = 400.0f;
    g.spots.clear();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 5; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 900.0f, 50.0f, 500.0f + r * 850.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(22, &cb) != 0) { std::printf("init22 failed\n"); return 1; }
    SInitEvent initEvent22{22, &cb, false};
    pevent(22, EVENT_INIT, &initEvent22);
    runFrames(22, 7200);
    pevent(22, EVENT_RELEASE, &rel);
    prelease(22);
    int nMex22 = 0, nVp22 = 0, nCv22 = 0, nBeaver22 = 0, nPower22 = 0;
    int nConv22 = 0, nNano22 = 0, nAir22 = 0, nRadar22 = 0, nDef22 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d == 2 || d == 29) nMex22++;
        if (d == 51) nVp22++;
        if (d == 52) nCv22++;
        if (d == 67) nBeaver22++;
        if (d == 4 || d == 58) nPower22++;
        if (d == 31 || d == 32) nConv22++;
        if (d == 16 || d == 61) nNano22++;
        if (d == 24) nAir22++;
        if (d == 12 || d == 63) nRadar22++;
        if (d == 7 || d == 19 || d == 62 || d == 59) nDef22++;
    }
    bool ok22 = g.badCommands == 0 && nVp22 >= 1 && nCv22 >= 2 && nBeaver22 == 0 &&
                nMex22 >= 12 && nPower22 >= 4 && nConv22 >= 2 && nNano22 >= 1 &&
                nAir22 == 0 && nRadar22 >= 1 && nDef22 >= 3;
    std::printf("worker-role scenario: mex=%d vp=%d armcv=%d beaver=%d power=%d conv=%d nano=%d air=%d radar=%d def=%d bad=%d\n",
                nMex22, nVp22, nCv22, nBeaver22, nPower22, nConv22, nNano22, nAir22, nRadar22, nDef22, g.badCommands);
    ok = ok && ok22;

    // Scenario 23: without a working fusion reactor the AI may build its
    // first T2 lab but must not scale a second T2 lab or start T3 gantry.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 120.0f; g.energyIncome = 600.0f;
    g.rejectBuildDefAlways = 30; // fusion placement always rejected
    g.spots.clear();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 5; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 900.0f, 50.0f, 500.0f + r * 850.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(23, &cb) != 0) { std::printf("init23 failed\n"); return 1; }
    SInitEvent initEvent23{23, &cb, false};
    pevent(23, EVENT_INIT, &initEvent23);
    runFrames(23, 13200);
    pevent(23, EVENT_RELEASE, &rel);
    prelease(23);
    int nT2Lab23 = 0, nGant23 = 0, nFusion23 = 0, nNano23 = 0, nDef23 = 0, nAA23 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d == 13) nT2Lab23++;
        if (d == 21) nGant23++;
        if (d == 30) nFusion23++;
        if (d == 16 || d == 61) nNano23++;
        if (d == 7 || d == 59) nDef23++;
        if (d == 19 || d == 62) nAA23++;
    }
    bool ok23 = g.badCommands == 0 && nFusion23 == 0 && nT2Lab23 <= 1 &&
                nGant23 == 0 && nNano23 >= 4 && (nDef23 + nAA23) >= 4;
    std::printf("gates scenario: t2labs=%d gantry=%d fusion=%d nano=%d def=%d aa=%d bad=%d\n",
                nT2Lab23, nGant23, nFusion23, nNano23, nDef23, nAA23, g.badCommands);
    ok = ok && ok23;

    // Scenario 24: steep hill/cliff near the base must be rejected by the
    // footprint height/slope check; no build orders may be issued on it.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.hillX = 500.0f; g.hillZ = 500.0f; g.hillR = 180.0f; g.hillH = 300.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(24, &cb) != 0) { std::printf("init24 failed\n"); return 1; }
    SInitEvent initEvent24{24, &cb, false};
    pevent(24, EVENT_INIT, &initEvent24);
    runFrames(24, 3600);
    pevent(24, EVENT_RELEASE, &rel);
    prelease(24);
    int nBuild24 = 0, nLab24 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def != 1 && kv.second.def != 10) nBuild24++;
        if (kv.second.def == 3) nLab24++;
    }
    bool ok24 = g.badCommands == 0 && g.hillOrders == 0 && nBuild24 >= 3 && nLab24 >= 1;
    std::printf("hill scenario: hillOrders=%d built=%d lab=%d bad=%d\n",
                g.hillOrders, nBuild24, nLab24, g.badCommands);
    ok = ok && ok24;

    // Scenario 25: commander building a long structure (20 s) with its
    // nanoframe already visible (pending task dropped) must not be mistaken
    // for a stuck walker and interrupted/recalled in a loop.
    g = World{};
    setupDefs();
    g.spawnOwnFrames = true;
    g.buildFrames = 600;
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.metalIncome = 20.0f; g.energyIncome = 100.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(25, &cb) != 0) { std::printf("init25 failed\n"); return 1; }
    SInitEvent initEvent25{25, &cb, false};
    pevent(25, EVENT_INIT, &initEvent25);
    runFrames(25, 4200);
    pevent(25, EVENT_RELEASE, &rel);
    prelease(25);
    int nLab25 = 0, nEnergy25 = 0;
    for (auto& kv : g.units) {
        if (kv.second.beingBuilt) continue;
        if (kv.second.def == 3) nLab25++;
        if (kv.second.def == 4 || kv.second.def == 58) nEnergy25++;
    }
    bool ok25 = g.badCommands == 0 && nLab25 >= 1 && nEnergy25 >= 1 &&
                g.logText.find("commander recalled") == std::string::npos;
    std::printf("commander-build scenario: lab=%d energy=%d recalled=%d bad=%d\n",
                nLab25, nEnergy25,
                int(g.logText.find("commander recalled") != std::string::npos), g.badCommands);
    ok = ok && ok25;

    // Scenario 26: overflow resource sharing sends excess metal/energy to a
    // much poorer allied team once every 30 seconds.
    g = World{};
    setupDefs();
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.metalIncome = 20.0f; g.energyIncome = 100.0f;
    g.teamCount = 2; g.myTeam = 1;
    g.allyTeamMetalCurrent = 100.0f; g.allyTeamEnergyCurrent = 100.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(26, &cb) != 0) { std::printf("init26 failed\n"); return 1; }
    SInitEvent initEvent26{26, &cb, false};
    pevent(26, EVENT_INIT, &initEvent26);
    runFrames(26, 1800);
    pevent(26, EVENT_RELEASE, &rel);
    prelease(26);
    bool ok26 = g.badCommands == 0 && g.shareOrders >= 1;
    std::printf("resource-share scenario: shares=%d bad=%d\n", g.shareOrders, g.badCommands);
    ok = ok && ok26;

    // Scenario 27: long T3 gantry construction (> 2 min timer) whose reported
    // model midPos is offset 60 elmos from the build site (large 12x12
    // footprint). The builder is lost mid-build and another T2 constructor must
    // resume the same unfinished gantry. Must not fail/skip the site or issue a
    // duplicate gantry.
    g = World{};
    setupDefs();
    g.mapW = 8000.0f; g.mapH = 6000.0f;
    g.metalIncome = 140.0f; g.energyIncome = 600.0f;
    g.spawnOwnFrames = true;
    g.ownFrameDX = 60.0f; g.ownFrameDZ = 0.0f;
    g.buildFrames = 90;
    g.buildFramesByDef[21] = 6000;
    g.defs[21].xsize = 12; g.defs[21].zsize = 12;
    g.spots.clear();
    for (int i = 0; i < 6; ++i)
        g.spots.insert(g.spots.end(), {700.0f + i * 130.0f, 50.0f, 800.0f + (i % 3) * 120.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    g.units[900] = {900, 39, 260.0f, 50.0f, 260.0f, false, -1, 1000.0f, 1000.0f};
    int nextId27 = 1000;
    auto add27 = [&](int def) {
        int id = nextId27++;
        Unit u;
        u.id = id; u.def = def;
        int k = id - 1000;
        u.x = 3000.0f + float(k % 14) * 150.0f;
        u.z = 300.0f + float(k / 14) * 150.0f;
        u.health = g.defs[def].health; u.maxHealth = u.health; u.team = 1;
        g.units[id] = u;
    };
    for (int i = 0; i < 6; ++i) {
        int id = nextId27++;
        Unit u;
        u.id = id; u.def = 29;
        u.x = g.spots[i * 3]; u.z = g.spots[i * 3 + 2];
        u.health = g.defs[29].health; u.maxHealth = u.health; u.team = 1;
        g.units[id] = u;
    }
    for (int i = 0; i < 2; ++i) add27(3);
    for (int i = 0; i < 2; ++i) add27(13);
    for (int i = 0; i < 2; ++i) add27(24);
    for (int i = 0; i < 2; ++i) add27(55);
    for (int i = 0; i < 24; ++i) add27(4);
    for (int i = 0; i < 11; ++i) add27(23);
    for (int i = 0; i < 3; ++i) add27(30);
    for (int i = 0; i < 40; ++i) add27(16);
    for (int i = 0; i < 34; ++i) add27(31);
    for (int i = 0; i < 13; ++i) add27(7);
    for (int i = 0; i < 8; ++i) add27(19);
    for (int i = 0; i < 10; ++i) add27(12);
    for (int i = 0; i < 4; ++i) add27(33);
    add27(36); add27(37); add27(38);
    for (int i = 0; i < 8; ++i) add27(15);
    if (pinit(27, &cb) != 0) { std::printf("init27 failed\n"); return 1; }
    SInitEvent initEvent27{27, &cb, false};
    pevent(27, EVENT_INIT, &initEvent27);
    for (int frame = 0; frame <= 7000; ++frame) {
        g.frame = frame;
        advanceWorld();
        if (frame == 1500) {
            // Original builder is lost mid-gantry; a fresh T2 builder arrives.
            g.units.erase(900);
            Unit h;
            h.id = 950; h.def = 39;
            h.x = 260.0f; h.z = 320.0f;
            h.health = 1000.0f; h.maxHealth = 1000.0f; h.team = 1;
            g.units[950] = h;
        }
        SUpdateEvent ev{frame};
        pevent(27, EVENT_UPDATE, &ev);
    }
    pevent(27, EVENT_RELEASE, &rel);
    prelease(27);
    int nGantry27 = 0, nGantryBuilt27 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def != 21) continue;
        nGantry27++;
        if (!kv.second.beingBuilt) nGantryBuilt27++;
    }
    int gantryOrders27 = g.buildOrdersByDef[21];
    bool failedGantry27 =
        g.logText.find("build task failed def=armgant") != std::string::npos;
    bool ok27 = g.badCommands == 0 && gantryOrders27 >= 2 && nGantryBuilt27 == 1 &&
                nGantry27 == 1 && !failedGantry27;
    std::printf("long-gantry scenario: orders=%d built=%d units=%d failed=%d bad=%d\n",
                gantryOrders27, nGantryBuilt27, nGantry27, int(failedGantry27),
                g.badCommands);
    ok = ok && ok27;

    // Scenario 28: commander walking slowly toward a distant bot-lab site
    // (simulated as no position change while the long build order is active).
    // The removed v0.1.33-v0.1.36 stuck-walking recall used to interrupt the
    // lab mid-build and send the commander to build power instead. It must
    // finish the lab without any recall or duplicate/erased lab order.
    g = World{};
    setupDefs();
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.metalIncome = 20.0f; g.energyIncome = 100.0f;
    g.buildFrames = 900; // 30-second lab build, longer than old 8 s recall timer
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(28, &cb) != 0) { std::printf("init28 failed\n"); return 1; }
    SInitEvent initEvent28{28, &cb, false};
    pevent(28, EVENT_INIT, &initEvent28);
    runFrames(28, 6000);
    pevent(28, EVENT_RELEASE, &rel);
    prelease(28);
    int nLab28 = 0;
    for (auto& kv : g.units) if (kv.second.def == 3) nLab28++;
    int labOrders28 = g.buildOrdersByDef[3];
    bool recalled28 = g.logText.find("commander recalled") != std::string::npos;
    bool ok28 = g.badCommands == 0 && nLab28 >= 1 && labOrders28 == 1 && !recalled28;
    std::printf("commander-slowwalk scenario: lab=%d labOrders=%d recalled=%d bad=%d\n",
                nLab28, labOrders28, int(recalled28), g.badCommands);
    ok = ok && ok28;

    // Scenario 29: an allied AI's hidden under-construction extractor
    // nanoframe (neutral, first 5%) occupies a metal spot. KorgAI must not
    // race/order a second extractor on that same spot.
    g = World{};
    setupDefs();
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.metalIncome = 35.0f; g.energyIncome = 120.0f;
    g.spots = {260.0f, 50.0f, 240.0f, 520.0f, 50.0f, 520.0f,
               900.0f, 50.0f, 600.0f, 1400.0f, 50.0f, 1000.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    // Allied under-construction extractor nanoframe (team 3) on first spot.
    g.neutralUnits[500] = {500, 29, 260.0f, 50.0f, 240.0f, true, -1, 300.0f, 300.0f, 3};
    g.blockedMexX = 260.0f; g.blockedMexZ = 240.0f;
    if (pinit(29, &cb) != 0) { std::printf("init29 failed\n"); return 1; }
    SInitEvent initEvent29{29, &cb, false};
    pevent(29, EVENT_INIT, &initEvent29);
    runFrames(29, 3600);
    pevent(29, EVENT_RELEASE, &rel);
    prelease(29);
    int nMex29 = 0;
    for (auto& kv : g.units) if (kv.second.def == 2 || kv.second.def == 29) nMex29++;
    bool ok29 = g.badCommands == 0 && g.mexOrdersAtBlockedSpot == 0 && nMex29 >= 2;
    std::printf("neutral-ally-mex scenario: mex=%d blockedOrders=%d bad=%d\n",
                nMex29, g.mexOrdersAtBlockedSpot, g.badCommands);
    ok = ok && ok29;

    // Scenario 30: resource cushion. With a low bank/income and all opening
    // basics already present, idle builders must not start multiple expensive
    // buildings simultaneously and drain metal needed by factories.
    g = World{};
    setupDefs();
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.metalIncome = 20.0f; g.energyIncome = 80.0f;
    g.metalCurrent = 30.0f; g.energyCurrent = 300.0f;
    g.spots = {600.0f, 50.0f, 500.0f, 1000.0f, 50.0f, 600.0f,
               1500.0f, 50.0f, 700.0f, 2000.0f, 50.0f, 900.0f,
               2400.0f, 50.0f, 1100.0f, 2800.0f, 50.0f, 1400.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    int nid30 = 1000;
    auto seed30 = [&](int def, float x, float z) {
        Unit u;
        u.id = nid30++;
        u.def = def; u.x = x; u.z = z; u.team = 1;
        u.health = g.defs[def].health; u.maxHealth = u.health;
        g.units[u.id] = u;
    };
    for (int i = 0; i < 6; ++i) seed30(2, g.spots[i * 3], g.spots[i * 3 + 2]);
    seed30(3, 500.0f, 300.0f);      // T1 lab
    for (int i = 0; i < 4; ++i) seed30(4, 700.0f + i * 80.0f, 300.0f); // 4 power
    seed30(16, 800.0f, 400.0f);     // nano
    seed30(31, 900.0f, 400.0f);     // converter
    seed30(19, 700.0f, 500.0f);     // AA
    seed30(7, 800.0f, 500.0f);      // LLT
    seed30(7, 900.0f, 500.0f);      // LLT
    seed30(19, 1000.0f, 500.0f);    // AA (4 defenses total)
    seed30(24, 1100.0f, 300.0f);    // air plant
    seed30(12, 1200.0f, 400.0f);    // radar
    for (int i = 0; i < 8; ++i) seed30(15, 1300.0f + i * 40.0f, 500.0f); // army
    for (int i = 0; i < 6; ++i) seed30(5, 900.0f + i * 50.0f, 700.0f);   // constructors
    if (pinit(30, &cb) != 0) { std::printf("init30 failed\n"); return 1; }
    SInitEvent initEvent30{30, &cb, false};
    pevent(30, EVENT_INIT, &initEvent30);
    runFrames(30, 360);
    pevent(30, EVENT_RELEASE, &rel);
    prelease(30);
    int expensiveOrders30 = 0;
    for (auto& kv : g.buildingOrdersByDef) {
        auto dit = g.defs.find(kv.first);
        if (dit != g.defs.end() && dit->second.metal > 110.0f)
            expensiveOrders30 += kv.second;
    }
    bool ok30 = g.badCommands == 0 && expensiveOrders30 >= 1 &&
                g.maxConcurrentExpensive >= 1;
    std::printf("budget-cushion scenario: expensiveOrders=%d maxConcurrent=%d bad=%d\n",
                expensiveOrders30, g.maxConcurrentExpensive, g.badCommands);
    ok = ok && ok30;

    // Scenario 31: converter discovery by Legion-style "econv" name when
    // metalMake metadata is absent (real Legion legeconv/legadveconv bug).
    g = World{};
    setupDefs();
    g.defs[31].name = "armaeconv";
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.metalIncome = 30.0f; g.energyIncome = 150.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(31, &cb) != 0) { std::printf("init31 failed\n"); return 1; }
    SInitEvent initEvent31{31, &cb, false};
    pevent(31, EVENT_INIT, &initEvent31);
    runFrames(31, 3600);
    pevent(31, EVENT_RELEASE, &rel);
    prelease(31);
    int nConv31 = 0;
    for (auto& kv : g.units) if (kv.second.def == 31) nConv31++;
    bool ok31 = g.badCommands == 0 && nConv31 >= 1;
    std::printf("econv-name scenario: conv=%d bad=%d\n", nConv31, g.badCommands);
    ok = ok && ok31;

    // Scenario 32: T2 plan with realistic build durations. The T2 lab is
    // ordered at the competitive 5:00 gate (300 s) and must finish before the
    // 10-minute mark with a 90 s build time.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 55.0f; g.energyIncome = 300.0f;
    g.buildFrames = 300;
    g.buildFramesByDef[3] = 900;     // T1 lab 30 s
    g.buildFramesByDef[24] = 600;    // air plant 20 s
    g.buildFramesByDef[13] = 2700;   // T2 lab 90 s
    g.factoryBuildFrames = 600;      // slower factory production (20 s/unit)
    g.spots.clear();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 5; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 900.0f, 50.0f, 500.0f + r * 850.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(32, &cb) != 0) { std::printf("init32 failed\n"); return 1; }
    SInitEvent initEvent32{32, &cb, false};
    pevent(32, EVENT_INIT, &initEvent32);
    runFrames(32, 600 * 30);
    pevent(32, EVENT_RELEASE, &rel);
    prelease(32);
    int nT2Lab32 = 0;
    for (auto& kv : g.units) if (kv.second.def == 13) nT2Lab32++;
    bool ordered32 = g.logText.find("t2 plan: lab ordered at 360.0s") != std::string::npos;
    bool ok32 = g.badCommands == 0 && nT2Lab32 >= 1 && ordered32 &&
                g.logText.find("t2 plan: lab complete") != std::string::npos;
    std::printf("t2-timing scenario: t2labs=%d ordered390=%d complete=%d bad=%d\n",
                nT2Lab32, int(ordered32),
                int(g.logText.find("t2 plan: lab complete") != std::string::npos),
                g.badCommands);
    ok = ok && ok32;

    // Scenario 33: factories near a hill/shoreline must keep a clear flat
    // apron away from both, and rally/gather waypoints must not land in water
    // or on the hill.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.hillX = 700.0f; g.hillZ = 300.0f; g.hillR = 220.0f; g.hillH = 350.0f;
    g.hasWater = true; g.waterStartX = 950.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 300.0f, 50.0f, 300.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(33, &cb) != 0) { std::printf("init33 failed\n"); return 1; }
    SInitEvent initEvent33{33, &cb, false};
    pevent(33, EVENT_INIT, &initEvent33);
    runFrames(33, 4200);
    pevent(33, EVENT_RELEASE, &rel);
    prelease(33);
    int nLab33 = 0, nFactory33 = 0;
    bool terrainOk33 = true;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d != 3 && d != 24 && d != 13) continue;
        if (d == 3) nLab33++;
        nFactory33++;
        float fx = kv.second.x, fz = kv.second.z;
        if (std::sqrt((fx - g.hillX) * (fx - g.hillX) + (fz - g.hillZ) * (fz - g.hillZ)) < 400.0f)
            terrainOk33 = false;
        if (fx > g.waterStartX - 180.0f) terrainOk33 = false;
        for (int k = 0; k < 8; ++k) {
            float a = 2.0f * 3.14159265f * float(k) / 8.0f;
            float h = worldElevation(fx + std::cos(a) * 170.0f, fz + std::sin(a) * 170.0f);
            if (h < 2.0f || (g.hillR > 0.0f && h > 60.0f)) terrainOk33 = false;
        }
    }
    bool ok33 = g.badCommands == 0 && nLab33 >= 1 && nFactory33 >= 1 &&
                terrainOk33 && g.badWaypointOrders == 0 &&
                g.logText.find("base rally at") != std::string::npos;
    std::printf("terrain-factory scenario: lab=%d factories=%d terrainOk=%d badWaypoints=%d bad=%d\n",
                nLab33, nFactory33, int(terrainOk33), g.badWaypointOrders, g.badCommands);
    ok = ok && ok33;

    // Scenario 34: a combat unit holding a long stale order while stationary
    // on rough ground must receive spaced lateral recovery waypoints on open
    // ground instead of staying stuck forever.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 10.0f; g.energyIncome = 30.0f;
    g.fightBusyFrames = 1800;
    g.hillX = 900.0f; g.hillZ = 600.0f; g.hillR = 180.0f; g.hillH = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    g.units[20] = {20, 6, 650.0f, 50.0f, 600.0f, false, -1, 150.0f, 150.0f};
    if (pinit(34, &cb) != 0) { std::printf("init34 failed\n"); return 1; }
    SInitEvent initEvent34{34, &cb, false};
    pevent(34, EVENT_INIT, &initEvent34);
    runFrames(34, 1500);
    pevent(34, EVENT_RELEASE, &rel);
    prelease(34);
    bool ok34 = g.badCommands == 0 && g.fightOrders >= 3 &&
                g.badWaypointOrders == 0 &&
                g.logText.find("stuck recovery") != std::string::npos;
    std::printf("stuck-recovery scenario: fights=%d badWaypoints=%d log=%d bad=%d\n",
                g.fightOrders, g.badWaypointOrders,
                int(g.logText.find("stuck recovery") != std::string::npos), g.badCommands);
    ok = ok && ok34;

    // Scenario 35: compact clustered base layout and starter-factory discipline.
    // Before T2 there must be exactly one land factory, no air factory, one
    // base radar, converters hugging the power cluster, and turrets close to
    // the factory/economy anchors rather than spread around the map. The early
    // sequence keeps static AA for after T2, so no AA tower is required yet.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(35, &cb) != 0) { std::printf("init35 failed\n"); return 1; }
    SInitEvent initEvent35{35, &cb, false};
    pevent(35, EVENT_INIT, &initEvent35);
    runFrames(35, 7200);
    pevent(35, EVENT_RELEASE, &rel);
    prelease(35);
    int nLandFac35 = 0, nAirFac35 = 0, nPower35 = 0, nConv35 = 0, nAA35 = 0, nDef35 = 0, nRadar35 = 0;
    std::vector<std::pair<float, float>> facPos35, econPos35, aaPos35, defPos35, radarPos35;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d == 3) { nLandFac35++; facPos35.push_back({kv.second.x, kv.second.z}); }
        if (d == 24) nAirFac35++;
        if (d == 4 || d == 58 || d == 23) { nPower35++; econPos35.push_back({kv.second.x, kv.second.z}); }
        if (d == 31 || d == 32) { nConv35++; econPos35.push_back({kv.second.x, kv.second.z}); }
        if (d == 19 || d == 62) { nAA35++; aaPos35.push_back({kv.second.x, kv.second.z}); }
        if (d == 7 || d == 59) { nDef35++; defPos35.push_back({kv.second.x, kv.second.z}); }
        if (d == 12 || d == 63) { nRadar35++; radarPos35.push_back({kv.second.x, kv.second.z}); }
    }
    auto nearestEconDist = [&](float x, float z) {
        float best = 1e9f;
        for (const auto& e : econPos35) {
            float d = std::sqrt((x - e.first) * (x - e.first) + (z - e.second) * (z - e.second));
            if (d < best) best = d;
        }
        return best;
    };
    auto nearestFacDist = [&](float x, float z) {
        float best = 1e9f;
        for (const auto& f : facPos35) {
            float d = std::sqrt((x - f.first) * (x - f.first) + (z - f.second) * (z - f.second));
            if (d < best) best = d;
        }
        return best;
    };
    float maxEconNearest = 0.0f, maxAADist = 0.0f, maxDefDist = 0.0f, maxRadarFacDist = 0.0f;
    for (size_t i = 0; i < econPos35.size(); ++i) {
        float nearestOther = 1e9f;
        for (size_t j = 0; j < econPos35.size(); ++j) {
            if (i == j) continue;
            float dx = econPos35[i].first - econPos35[j].first;
            float dz = econPos35[i].second - econPos35[j].second;
            nearestOther = std::min(nearestOther, std::sqrt(dx * dx + dz * dz));
        }
        if (econPos35.size() > 1) maxEconNearest = std::max(maxEconNearest, nearestOther);
    }
    for (const auto& a : aaPos35)
        maxAADist = std::max(maxAADist, std::min(nearestFacDist(a.first, a.second),
                                                  nearestEconDist(a.first, a.second)));
    for (const auto& d : defPos35) {
        float baseD = std::min(nearestFacDist(d.first, d.second),
                               nearestEconDist(d.first, d.second));
        if (baseD > 650.0f) {
            // Dedicated outer-extractor towers are allowed to sit far from the
            // base core as long as they cover an outer extractor.
            bool coversOuter = false;
            for (auto& kv : g.units) {
                if (kv.second.def != 2 && kv.second.def != 29) continue;
                float hx = kv.second.x - 200.0f, hz = kv.second.z - 200.0f;
                if (std::sqrt(hx * hx + hz * hz) <= 1200.0f) continue;
                float dx = d.first - kv.second.x, dz = d.second - kv.second.z;
                if (std::sqrt(dx * dx + dz * dz) <= 650.0f) {
                    coversOuter = true;
                    break;
                }
            }
            if (coversOuter) continue;
        }
        maxDefDist = std::max(maxDefDist, baseD);
    }
    for (const auto& r : radarPos35)
        maxRadarFacDist = std::max(maxRadarFacDist, nearestFacDist(r.first, r.second));
    bool ok35 = g.badCommands == 0 && nLandFac35 == 1 && nAirFac35 == 0 &&
                nPower35 >= 4 && nConv35 >= 1 && nDef35 >= 1 &&
                nRadar35 == 1 && maxEconNearest <= 170.0f &&
                maxAADist <= 650.0f && maxDefDist <= 650.0f &&
                maxRadarFacDist <= 650.0f;
    std::printf("cluster-layout scenario: landFac=%d airFac=%d power=%d conv=%d aa=%d def=%d radar=%d econNear=%.0f aaDist=%.0f defDist=%.0f radarDist=%.0f bad=%d\n",
                nLandFac35, nAirFac35, nPower35, nConv35, nAA35, nDef35, nRadar35,
                maxEconNearest, maxAADist, maxDefDist, maxRadarFacDist, g.badCommands);
    ok = ok && ok35;

    // Scenario 36: Cortex low-income case. Even with a modest 32 metal/s
    // economy the fresh-log gate orders T2 at 6:30 and it finishes before the
    // 10-minute mark.
    g = World{};
    setupDefs();
    addCortexDefs();
    g.mapW = 12000.0f; g.mapH = 9000.0f;
    g.metalIncome = 32.0f; g.energyIncome = 300.0f;
    g.buildFrames = 300;
    g.factoryBuildFrames = 600;
    g.buildFramesByDef[46] = 2700; // Cortex T2 lab: 90 s
    g.spots.clear();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 5; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 1900.0f, 50.0f, 500.0f + r * 1500.0f});
    g.units[10] = {10, 48, 2000.0f, 50.0f, 2000.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(36, &cb) != 0) { std::printf("init36 failed\n"); return 1; }
    SInitEvent initEvent36{36, &cb, false};
    pevent(36, EVENT_INIT, &initEvent36);
    runFrames(36, 600 * 30);
    pevent(36, EVENT_RELEASE, &rel);
    prelease(36);
    int nT2Lab36 = 0, nAirFac36 = 0, nConv36 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 46) nT2Lab36++;
        if (kv.second.def == 70) nAirFac36++;
        if (kv.second.def == 31 || kv.second.def == 32) nConv36++;
    }
    bool ordered36 = g.logText.find("t2 plan: lab ordered at 360.0s") != std::string::npos;
    bool ok36 = g.badCommands == 0 && nT2Lab36 >= 1 && ordered36 &&
                g.logText.find("t2 plan: lab complete") != std::string::npos;
    std::printf("cortex-t2-timing scenario: t2labs=%d airFac=%d conv=%d ordered390=%d complete=%d bad=%d\n",
                nT2Lab36, nAirFac36, nConv36, int(ordered36),
                int(g.logText.find("t2 plan: lab complete") != std::string::npos), g.badCommands);
    ok = ok && ok36;

    // Scenario 37: factory nano floors. Starter T1 lab gets >=2 nanos in
    // build reach and the T2 lab gets >=4 while/after being built; at income
    // 60 only one air plant is added after T2, not a factory swarm.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(37, &cb) != 0) { std::printf("init37 failed\n"); return 1; }
    SInitEvent initEvent37{37, &cb, false};
    pevent(37, EVENT_INIT, &initEvent37);
    runFrames(37, 420 * 30);
    pevent(37, EVENT_RELEASE, &rel);
    prelease(37);
    int nT1Lab37 = 0, nT2Lab37 = 0, nAirFac37 = 0, nNanoT1 = 0, nNanoT2 = 0;
    std::vector<std::pair<float, float>> nanos37;
    for (auto& kv : g.units) {
        if (kv.second.def == 3) nT1Lab37++;
        if (kv.second.def == 13) nT2Lab37++;
        if (kv.second.def == 24) nAirFac37++;
        if (kv.second.def == 16) nanos37.push_back({kv.second.x, kv.second.z});
    }
    for (auto& kv : g.units) {
        if (kv.second.def != 3 && kv.second.def != 13) continue;
        for (const auto& np : nanos37) {
            float dx = kv.second.x - np.first, dz = kv.second.z - np.second;
            if (dx * dx + dz * dz <= 380.0f * 380.0f) {
                if (kv.second.def == 3) nNanoT1++;
                else nNanoT2++;
            }
        }
    }
    bool ok37 = g.badCommands == 0 && nT1Lab37 >= 1 && nT2Lab37 >= 1 &&
                nNanoT1 >= 2 && nNanoT2 >= 4 && nAirFac37 >= 1 && nAirFac37 <= 1;
    std::printf("factory-nano scenario: t1labs=%d t2labs=%d airFac=%d nanoT1=%d nanoT2=%d bad=%d\n",
                nT1Lab37, nT2Lab37, nAirFac37, nNanoT1, nNanoT2, g.badCommands);
    ok = ok && ok37;

    // Scenario 38: converter target follows actual surplus energy capacity.
    // With 140 energy income, one basic 70-E/s converter unit covers the
    // surplus; do not spam converters like the old income-scaled formula.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 45.0f; g.energyIncome = 140.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(38, &cb) != 0) { std::printf("init38 failed\n"); return 1; }
    SInitEvent initEvent38{38, &cb, false};
    pevent(38, EVENT_INIT, &initEvent38);
    runFrames(38, 3600);
    pevent(38, EVENT_RELEASE, &rel);
    prelease(38);
    int nConv38 = 0;
    for (auto& kv : g.units) if (kv.second.def == 31 || kv.second.def == 32) nConv38++;
    bool ok38 = g.badCommands == 0 && nConv38 >= 1 && nConv38 <= 3 &&
                g.logText.find("converter economics: basic cap=70") != std::string::npos;
    std::printf("converter-surplus scenario: conv=%d bad=%d\n", nConv38, g.badCommands);
    ok = ok && ok38;

    // Scenario 39: focus fire uses the attack-unit command on a visible
    // priority target once a committed wave releases, instead of every unit
    // walking to one generic point.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4000.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    for (int i = 0; i < 4; ++i) {
        Unit u;
        u.id = 200 + i; u.def = 6;
        u.x = 830.0f + i * 20.0f; u.y = 50.0f; u.z = 610.0f;
        u.maxHealth = 100.0f; u.health = 100.0f; u.team = 1;
        g.units[u.id] = u;
    }
    Unit foe;
    foe.id = 5100; foe.def = 6; foe.x = 5000.0f; foe.y = 50.0f; foe.z = 3000.0f;
    foe.maxHealth = 100.0f; foe.health = 100.0f; foe.team = 2;
    g.enemyUnits[5100] = foe;
    if (pinit(39, &cb) != 0) { std::printf("init39 failed\n"); return 1; }
    SInitEvent initEvent39{39, &cb, false};
    pevent(39, EVENT_INIT, &initEvent39);
    runFrames(39, 180);
    pevent(39, EVENT_RELEASE, &rel);
    prelease(39);
    bool ok39 = g.badCommands == 0 && g.attackUnitOrders >= 1;
    std::printf("focus-fire scenario: attackUnitOrders=%d bad=%d\n",
                g.attackUnitOrders, g.badCommands);
    ok = ok && ok39;

    // Scenario 40: obsolete building reclaim. With enough replacement
    // converters and five fusion reactors standing, idle builders reclaim old
    // basic converters.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 20.0f; g.energyIncome = 80.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.spots = {600.0f, 50.0f, 500.0f, 1000.0f, 50.0f, 600.0f,
               1500.0f, 50.0f, 700.0f, 2000.0f, 50.0f, 900.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    int nid40 = 1000;
    auto seed40 = [&](int def, float x, float z) {
        Unit u; u.id = nid40++; u.def = def; u.x = x; u.z = z;
        u.health = g.defs[def].health; u.maxHealth = u.health; u.team = 1;
        g.units[u.id] = u;
    };
    for (int i = 0; i < 4; ++i) seed40(2, g.spots[i * 3], g.spots[i * 3 + 2]);
    seed40(3, 500.0f, 300.0f);
    for (int i = 0; i < 4; ++i) seed40(4, 700.0f + i * 70.0f, 300.0f);
    seed40(16, 800.0f, 400.0f); seed40(19, 700.0f, 500.0f);
    seed40(7, 800.0f, 500.0f); seed40(12, 1200.0f, 400.0f);
    for (int i = 0; i < 8; ++i) seed40(31, 1000.0f + i * 40.0f, 700.0f);
    for (int i = 0; i < 4; ++i) seed40(32, 1300.0f + i * 90.0f, 700.0f);
    for (int i = 0; i < 5; ++i) seed40(30, 900.0f + i * 120.0f, 1250.0f);
    if (pinit(40, &cb) != 0) { std::printf("init40 failed\n"); return 1; }
    SInitEvent initEvent40{40, &cb, false};
    pevent(40, EVENT_INIT, &initEvent40);
    runFrames(40, 180);
    pevent(40, EVENT_RELEASE, &rel);
    prelease(40);
    bool ok40 = g.badCommands == 0 && g.reclaimOrders >= 1;
    std::printf("obsolete-reclaim scenario: reclaimOrders=%d bad=%d\n",
                g.reclaimOrders, g.badCommands);
    ok = ok && ok40;

    // Scenario 41: radar overlap/coverage and AA demand discipline. With one
    // home radar and one far uncovered extractor, a second radar covers the
    // outer extractor area (far from the home radar, never stacked at base).
    // With no enemy air seen, AA stays at cluster baseline.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 140.0f; g.energyIncome = 300.0f;
    g.spots = {600.0f, 50.0f, 500.0f, 1000.0f, 50.0f, 600.0f,
               1500.0f, 50.0f, 700.0f, 2000.0f, 50.0f, 900.0f,
               3000.0f, 50.0f, 2400.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    int nid41 = 1000;
    auto seed41 = [&](int def, float x, float z) {
        Unit u; u.id = nid41++; u.def = def; u.x = x; u.z = z;
        u.health = g.defs[def].health; u.maxHealth = u.health; u.team = 1;
        g.units[u.id] = u;
    };
    for (int i = 0; i < 5; ++i) seed41(2, g.spots[i * 3], g.spots[i * 3 + 2]);
    seed41(3, 500.0f, 300.0f);
    for (int i = 0; i < 4; ++i) seed41(4, 700.0f + i * 70.0f, 300.0f);
    seed41(16, 800.0f, 400.0f); seed41(19, 700.0f, 500.0f);
    seed41(7, 800.0f, 500.0f); seed41(12, 900.0f, 700.0f);
    seed41(31, 1000.0f, 450.0f);
    if (pinit(41, &cb) != 0) { std::printf("init41 failed\n"); return 1; }
    SInitEvent initEvent41{41, &cb, false};
    pevent(41, EVENT_INIT, &initEvent41);
    runFrames(41, 14400);
    pevent(41, EVENT_RELEASE, &rel);
    prelease(41);
    std::vector<std::pair<float, float>> radars41, aa41;
    for (auto& kv : g.units) {
        if (kv.second.def == 12 || kv.second.def == 63)
            radars41.push_back({kv.second.x, kv.second.z});
        if (kv.second.def == 19 || kv.second.def == 62)
            aa41.push_back({kv.second.x, kv.second.z});
    }
    bool radarOk41 = radars41.size() >= 2;
    float radarMin41 = 1e30f, radarMax41 = 0.0f;
    for (size_t i = 0; i < radars41.size(); ++i)
        for (size_t j = i + 1; j < radars41.size(); ++j) {
            float d = std::sqrt((radars41[i].first - radars41[j].first) *
                                (radars41[i].first - radars41[j].first) +
                                (radars41[i].second - radars41[j].second) *
                                (radars41[i].second - radars41[j].second));
            radarMin41 = std::min(radarMin41, d);
            radarMax41 = std::max(radarMax41, d);
        }
    if (!(radarMin41 >= 270.0f && radarMax41 >= 1000.0f)) radarOk41 = false;
    bool ok41 = g.badCommands == 0 && radarOk41 && aa41.size() <= 3;
    std::printf("radar-coverage scenario: radars=%zu minSep=%.0f spread=%.0f aa=%zu bad=%d\n",
                radars41.size(), radarMin41, radarMax41, aa41.size(), g.badCommands);
    ok = ok && ok41;

    // Scenario 42: seeing enemy T2/heavy units raises tech urgency so the T2
    // lab can be ordered from the earlier 3:00 gate.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    Unit enemyHeavy;
    enemyHeavy.id = 5200; enemyHeavy.def = 22;
    enemyHeavy.x = 4000.0f; enemyHeavy.y = 50.0f; enemyHeavy.z = 3200.0f;
    enemyHeavy.maxHealth = 1800.0f; enemyHeavy.health = 1800.0f; enemyHeavy.team = 2;
    g.enemyUnits[5200] = enemyHeavy;
    if (pinit(42, &cb) != 0) { std::printf("init42 failed\n"); return 1; }
    SInitEvent initEvent42{42, &cb, false};
    pevent(42, EVENT_INIT, &initEvent42);
    runFrames(42, 7200);
    pevent(42, EVENT_RELEASE, &rel);
    prelease(42);
    bool techOrdered42 = g.logText.find("t2 plan: lab ordered at 180.0s") != std::string::npos;
    bool ok42 = g.badCommands == 0 && techOrdered42;
    std::printf("enemy-tech scenario: ordered180=%d bad=%d\n",
                int(techOrdered42), g.badCommands);
    ok = ok && ok42;

    // Scenario 43: high income with a nearly full metal bank must keep
    // factories producing beyond the old mIncome*18 cap instead of floating
    // metal while a small army sits idle.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 300.0f; g.energyIncome = 3000.0f;
    g.metalCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid43 = 1000;
        auto seed43 = [&](int def, float x, float z) {
            Unit u; u.id = nid43++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        for (int i = 0; i < 2; ++i) seed43(3, 420.0f + i * 80.0f, 320.0f);
        for (int i = 0; i < 2; ++i) seed43(13, 620.0f + i * 80.0f, 320.0f);
        for (int i = 0; i < 2; ++i) seed43(24, 820.0f + i * 80.0f, 420.0f);
        for (int i = 0; i < 12; ++i) seed43(16, 500.0f + (i % 6) * 60.0f, 460.0f + (i / 6) * 60.0f);
        for (int i = 0; i < 2; ++i) seed43(30, 1000.0f + i * 120.0f, 600.0f);
        for (int i = 0; i < 10; ++i) seed43(23, 1100.0f + (i % 5) * 70.0f, 700.0f + (i / 5) * 70.0f);
        for (int i = 0; i < 30; ++i) seed43(39, 300.0f + (i % 6) * 45.0f, 700.0f + (i / 6) * 45.0f);
    }
    if (pinit(43, &cb) != 0) { std::printf("init43 failed\n"); return 1; }
    SInitEvent initEvent43{43, &cb, false};
    pevent(43, EVENT_INIT, &initEvent43);
    runFrames(43, 2200);
    pevent(43, EVENT_RELEASE, &rel);
    prelease(43);
    float armyValue43 = 0.0f;
    int armyCount43 = 0;
    for (auto& kv : g.units) {
        auto dit = g.defs.find(kv.second.def);
        if (dit == g.defs.end() || !dit->second.attack || dit->second.builder) continue;
        if (dit->second.speed <= 0.0f) continue;
        armyValue43 += dit->second.metal;
        armyCount43++;
    }
    bool ok43 = g.badCommands == 0 && armyValue43 >= 8000.0f && armyCount43 >= 25;
    std::printf("army-storage scenario: value=%.0f count=%d bad=%d\n",
                armyValue43, armyCount43, g.badCommands);
    ok = ok && ok43;

    // Scenario 44: enemy aircraft near a spread-out base must raise the AA
    // target above the old 9-tower cap and place towers near outer anchors.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 220.0f; g.energyIncome = 2000.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid44 = 1000;
        auto seed44 = [&](int def, float x, float z) {
            Unit u; u.id = nid44++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed44(3, 420.0f, 320.0f);
        seed44(13, 650.0f, 340.0f);
        seed44(24, 880.0f, 460.0f);
        seed44(13, 1650.0f, 950.0f);
        seed44(2, 2600.0f, 1800.0f);
        seed44(2, 3200.0f, 2300.0f);
        seed44(2, 3600.0f, 2600.0f);
        seed44(2, 4000.0f, 3000.0f);
        for (int i = 0; i < 4; ++i) seed44(4, 520.0f + i * 70.0f, 300.0f);
        seed44(31, 1150.0f, 520.0f);
        for (int i = 0; i < 2; ++i) seed44(7, 560.0f + i * 80.0f, 420.0f);
        for (int i = 0; i < 10; ++i)
            seed44(5, 300.0f + (i % 5) * 40.0f, 900.0f + (i / 5) * 40.0f);
        for (int i = 0; i < 10; ++i) seed44(16, 500.0f + (i % 5) * 60.0f, 470.0f + (i / 5) * 60.0f);
        for (int i = 0; i < 2; ++i) seed44(30, 1050.0f + i * 120.0f, 650.0f);
        for (int i = 0; i < 8; ++i) seed44(23, 1150.0f + (i % 4) * 70.0f, 760.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 10; ++i) seed44(39, 300.0f + (i % 5) * 45.0f, 700.0f + (i / 5) * 45.0f);
        for (int i = 0; i < 4; ++i) {
            Unit air;
            air.id = 4600 + i; air.def = 26;
            air.x = 1150.0f + i * 60.0f; air.z = 850.0f + (i % 2) * 50.0f;
            air.maxHealth = g.defs[26].health; air.health = air.maxHealth; air.team = 2;
            g.enemyUnits[air.id] = air;
        }
    }
    if (pinit(44, &cb) != 0) { std::printf("init44 failed\n"); return 1; }
    SInitEvent initEvent44{44, &cb, false};
    pevent(44, EVENT_INIT, &initEvent44);
    runFrames(44, 3600);
    pevent(44, EVENT_RELEASE, &rel);
    prelease(44);
    int aaCount44 = 0;
    float maxAADist44 = 0.0f;
    for (auto& kv : g.units) {
        if (kv.second.def != 19 && kv.second.def != 62 && kv.second.def != 72) continue;
        aaCount44++;
        float d = std::sqrt((kv.second.x - 200.0f) * (kv.second.x - 200.0f) +
                            (kv.second.z - 200.0f) * (kv.second.z - 200.0f));
        maxAADist44 = std::max(maxAADist44, d);
    }
    bool ok44 = g.badCommands == 0 && aaCount44 >= 10 && maxAADist44 >= 600.0f;
    std::printf("aa-spread scenario: aa=%d maxDist=%.0f bad=%d\n",
                aaCount44, maxAADist44, g.badCommands);
    ok = ok && ok44;

    // Scenario 45: once fusion/nano/income gates are met, the first gantry,
    // nuke silo and LRPC must start even when the conservative construction
    // cushion would reject a >2400-metal project (they previously never left 0).
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 5000.0f;
    g.metalIncome = 200.0f; g.energyIncome = 3000.0f;
    g.metalCurrent = 800.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid45 = 1000;
        auto seed45 = [&](int def, float x, float z, bool beingBuilt = false) {
            Unit u; u.id = nid45++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            u.beingBuilt = beingBuilt;
            g.units[u.id] = u;
        };
        seed45(3, 420.0f, 330.0f);
        seed45(13, 650.0f, 340.0f);
        for (int i = 0; i < 4; ++i) seed45(2, 360.0f + i * 90.0f, 280.0f + (i % 2) * 80.0f);
        for (int i = 0; i < 4; ++i) seed45(4, 480.0f + i * 70.0f, 500.0f);
        for (int i = 0; i < 32; ++i)
            seed45(31, 1200.0f + (i % 8) * 70.0f, 900.0f + (i / 8) * 70.0f);
        for (int i = 0; i < 2; ++i) seed45(30, 800.0f + i * 110.0f, 450.0f);
        for (int i = 0; i < 16; ++i) seed45(16, 500.0f + (i % 6) * 55.0f, 560.0f + (i / 6) * 55.0f);
        for (int i = 0; i < 14; ++i) seed45(23, 1000.0f + (i % 5) * 70.0f, 620.0f + (i / 5) * 70.0f);
        for (int i = 0; i < 10; ++i) seed45(7, 560.0f + i * 50.0f, 680.0f);
        seed45(23, 1250.0f, 680.0f, true); // committed project keeps cushion active
        for (int i = 0; i < 20; ++i)
            seed45(39, 300.0f + (i % 5) * 45.0f, 750.0f + (i / 5) * 45.0f);
    }
    if (pinit(45, &cb) != 0) { std::printf("init45 failed\n"); return 1; }
    SInitEvent initEvent45{45, &cb, false};
    pevent(45, EVENT_INIT, &initEvent45);
    runFrames(45, 900);
    pevent(45, EVENT_RELEASE, &rel);
    prelease(45);
    int gantryOrders45 = g.buildOrdersByDef[21];
    int nukeOrders45 = g.buildOrdersByDef[37];
    int lrpcOrders45 = g.buildOrdersByDef[38];
    bool ok45 = g.badCommands == 0 && gantryOrders45 >= 1 &&
                nukeOrders45 >= 1 && lrpcOrders45 >= 1;
    std::printf("strategic-budget scenario: gantry=%d nuke=%d lrpc=%d bad=%d\n",
                gantryOrders45, nukeOrders45, lrpcOrders45, g.badCommands);
    ok = ok && ok45;

    // Scenario 46: a metal spot beyond a cliff face is walkable only by air,
    // so land constructors must not walk across the map to it (slope-aware
    // land reachability, not just elevation >= 2).
    g = World{};
    setupDefs();
    g.mapW = 1800.0f; g.mapH = 1200.0f;
    g.cliffX = 600.0f; g.cliffLow = 50.0f; g.cliffHigh = 260.0f;
    g.metalIncome = 20.0f; g.energyIncome = 300.0f;
    g.spots = {400.0f, 50.0f, 300.0f, 1200.0f, 260.0f, 300.0f};
    g.blockedMexX = 1200.0f; g.blockedMexZ = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    g.units[1000] = {1000, 2, 400.0f, 50.0f, 300.0f, false, -1, 100.0f, 100.0f};
    g.units[1001] = {1001, 5, 260.0f, 50.0f, 260.0f, false, -1, 100.0f, 100.0f};
    if (pinit(46, &cb) != 0) { std::printf("init46 failed\n"); return 1; }
    SInitEvent initEvent46{46, &cb, false};
    pevent(46, EVENT_INIT, &initEvent46);
    runFrames(46, 900);
    pevent(46, EVENT_RELEASE, &rel);
    prelease(46);
    bool ok46 = g.badCommands == 0 && g.mexOrdersAtBlockedSpot == 0;
    std::printf("cliff-mex scenario: farMexOrders=%d bad=%d\n",
                g.mexOrdersAtBlockedSpot, g.badCommands);
    ok = ok && ok46;

    // Scenario 47: after the T2 lab stands, stop new T1 wind/solar/basic
    // converters; build advanced solar/fusion/advanced converter and reclaim
    // excess basic power/converters once T2 replacements exist.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 220.0f; g.energyIncome = 1000.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.spots = {600.0f, 50.0f, 500.0f, 1000.0f, 50.0f, 600.0f,
               1500.0f, 50.0f, 700.0f, 2000.0f, 50.0f, 900.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid47 = 1000;
        auto seed47 = [&](int def, float x, float z) {
            Unit u; u.id = nid47++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        for (int i = 0; i < 4; ++i) seed47(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        seed47(3, 420.0f, 320.0f);
        seed47(13, 650.0f, 360.0f);
        for (int i = 0; i < 12; ++i) seed47(4, 800.0f + (i % 4) * 70.0f, 300.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 4; ++i) seed47(31, 1100.0f + i * 50.0f, 500.0f);
        for (int i = 0; i < 2; ++i) seed47(7, 560.0f + i * 80.0f, 560.0f);
        seed47(16, 520.0f, 480.0f);
        for (int i = 0; i < 6; ++i) seed47(5, 300.0f + i * 35.0f, 760.0f);
        for (int i = 0; i < 6; ++i) seed47(39, 320.0f + i * 35.0f, 900.0f);
    }
    if (pinit(47, &cb) != 0) { std::printf("init47 failed\n"); return 1; }
    SInitEvent initEvent47{47, &cb, false};
    pevent(47, EVENT_INIT, &initEvent47);
    runFrames(47, 5400);
    pevent(47, EVENT_RELEASE, &rel);
    prelease(47);
    int basicEnergy47 = 0, advEnergy47 = 0, fusion47 = 0;
    int basicConv47 = 0, advConv47 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 4 || kv.second.def == 58) basicEnergy47++;
        if (kv.second.def == 23) advEnergy47++;
        if (kv.second.def == 30) fusion47++;
        if (kv.second.def == 31) basicConv47++;
        if (kv.second.def == 32) advConv47++;
    }
    bool ok47 = g.badCommands == 0 && basicEnergy47 <= 12 && advEnergy47 >= 1 &&
                fusion47 >= 1 && advConv47 >= 1 && basicConv47 <= 4 &&
                g.reclaimOrders >= 1;
    std::printf("power-switch scenario: basicE=%d advE=%d fus=%d basicConv=%d advConv=%d reclaim=%d bad=%d\n",
                basicEnergy47, advEnergy47, fusion47, basicConv47, advConv47,
                g.reclaimOrders, g.badCommands);
    ok = ok && ok47;

    // Scenario 48: late power phase. Once an advanced fusion is buildable and
    // affordable, stop adding normal fusion and advanced solar; only advanced
    // fusion is added for power growth.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 5000.0f;
    g.metalIncome = 260.0f; g.energyIncome = 5000.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.defs[68] = {"armafus", 4000, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[68].health = 3000.0f; g.defs[68].xsize = 8; g.defs[68].zsize = 8;
    g.defs[39].builds.push_back(68);
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid48 = 1000;
        auto seed48 = [&](int def, float x, float z) {
            Unit u; u.id = nid48++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed48(2, 500.0f + i * 120.0f, 480.0f + (i % 2) * 90.0f);
        seed48(3, 420.0f, 320.0f);
        seed48(13, 650.0f, 360.0f);
        for (int i = 0; i < 12; ++i)
            seed48(4, 800.0f + (i % 4) * 70.0f, 300.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 2; ++i) seed48(30, 900.0f + i * 140.0f, 520.0f);
        for (int i = 0; i < 8; ++i)
            seed48(23, 1100.0f + (i % 4) * 80.0f, 620.0f + (i / 4) * 80.0f);
        for (int i = 0; i < 4; ++i) seed48(32, 1300.0f + i * 100.0f, 700.0f);
        for (int i = 0; i < 20; ++i)
            seed48(16, 560.0f + (i % 5) * 55.0f, 600.0f + (i / 5) * 55.0f);
        for (int i = 0; i < 2; ++i) seed48(7, 560.0f + i * 80.0f, 820.0f);
        for (int i = 0; i < 4; ++i) seed48(5, 300.0f + i * 35.0f, 900.0f);
        for (int i = 0; i < 8; ++i) seed48(39, 320.0f + i * 35.0f, 1040.0f);
    }
    if (pinit(48, &cb) != 0) { std::printf("init48 failed\n"); return 1; }
    SInitEvent initEvent48{48, &cb, false};
    pevent(48, EVENT_INIT, &initEvent48);
    runFrames(48, 3600);
    pevent(48, EVENT_RELEASE, &rel);
    prelease(48);
    int advFusion48 = 0, fusion48 = 0, advEnergy48 = 0, basicEnergy48 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 68) advFusion48++;
        if (kv.second.def == 30) fusion48++;
        if (kv.second.def == 23) advEnergy48++;
        if (kv.second.def == 4 || kv.second.def == 58) basicEnergy48++;
    }
    bool ok48 = g.badCommands == 0 && advFusion48 >= 1 &&
                g.buildOrdersByDef[68] >= 1 &&
                g.buildOrdersByDef[30] == 0 && g.buildOrdersByDef[23] == 0 &&
                fusion48 <= 2 && advEnergy48 <= 8 && basicEnergy48 <= 12;
    std::printf("adv-fusion scenario: advFus=%d fus=%d advE=%d basicE=%d orders68=%d orders30=%d orders23=%d bad=%d\n",
                advFusion48, fusion48, advEnergy48, basicEnergy48,
                g.buildOrdersByDef[68], g.buildOrdersByDef[30], g.buildOrdersByDef[23],
                g.badCommands);
    ok = ok && ok48;

    // Scenario 49: base street grid. Non-extractor structures must stay out of
    // the reserved crossing lanes sized from the widest fielded ground hull.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 200.0f; g.energyIncome = 1000.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.spots.clear();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 5; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 850.0f, 50.0f, 500.0f + r * 700.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(49, &cb) != 0) { std::printf("init49 failed\n"); return 1; }
    SInitEvent initEvent49{49, &cb, false};
    pevent(49, EVENT_INIT, &initEvent49);
    runFrames(49, 5400);
    pevent(49, EVENT_RELEASE, &rel);
    prelease(49);
    auto laneDist49 = [](float v) {
        const float pitch = 720.0f;
        const float phase = 360.0f;
        float k = std::floor((v - phase) / pitch + 0.5f);
        return std::fabs(v - (phase + k * pitch));
    };
    int structures49 = 0, streetHits49 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        auto dit = g.defs.find(d);
        if (dit == g.defs.end()) continue;
        if (dit->second.speed > 1.0f || dit->second.builder) continue;
        if (d == 2 || d == 29) continue; // extractors sit on map spots
        if (std::sqrt((kv.second.x - 200.0f) * (kv.second.x - 200.0f) +
                      (kv.second.z - 200.0f) * (kv.second.z - 200.0f)) > 1600.0f) continue;
        structures49++;
        if (laneDist49(kv.second.x) < 40.0f ||
            laneDist49(kv.second.z) < 40.0f)
            streetHits49++;
    }
    bool ok49 = g.badCommands == 0 && structures49 >= 20 && streetHits49 == 0 &&
                g.logText.find("base streets half=") != std::string::npos;
    std::printf("street-grid scenario: structures=%d inLane=%d bad=%d\n",
                structures49, streetHits49, g.badCommands);
    ok = ok && ok49;

    // Scenario 50: footprint-pitch economy blocks. Wind/solar generators must
    // pack edge-to-edge on their own 32-elmo lattice instead of leaving a
    // large gap per building, and the base axis must be cardinal.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.minWind = 10.0f; g.maxWind = 14.0f;
    g.metalIncome = 60.0f; g.energyIncome = 600.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(50, &cb) != 0) { std::printf("init50 failed\n"); return 1; }
    SInitEvent initEvent50{50, &cb, false};
    pevent(50, EVENT_INIT, &initEvent50);
    runFrames(50, 3000);
    pevent(50, EVENT_RELEASE, &rel);
    prelease(50);
    std::vector<std::pair<float, float>> winds50;
    for (auto& kv : g.units) {
        if (kv.second.def == 58 || kv.second.def == 4)
            winds50.push_back({kv.second.x, kv.second.z});
    }
    float minWindPair50 = 1e9f;
    for (size_t i = 0; i < winds50.size(); ++i)
        for (size_t j = i + 1; j < winds50.size(); ++j) {
            float dx = winds50[i].first - winds50[j].first;
            float dz = winds50[i].second - winds50[j].second;
            minWindPair50 = std::min(minWindPair50, std::sqrt(dx * dx + dz * dz));
        }
    bool cardinalAxis50 = g.logText.find("axis=(1.00,0.00)") != std::string::npos ||
                          g.logText.find("axis=(-1.00,0.00)") != std::string::npos ||
                          g.logText.find("axis=(0.00,1.00)") != std::string::npos ||
                          g.logText.find("axis=(0.00,-1.00)") != std::string::npos;
    bool ok50 = g.badCommands == 0 && winds50.size() >= 4 &&
                minWindPair50 <= 36.0f && cardinalAxis50;
    std::printf("compact-eco scenario: winds=%zu minPair=%.0f cardinalAxis=%d bad=%d\n",
                winds50.size(), minWindPair50, int(cardinalAxis50), g.badCommands);
    ok = ok && ok50;

    // Scenario 51: heavy power band. With the enemy due east (+X), a fusion
    // reactor must be placed behind the factory anchor (smaller X) rather than
    // on the enemy-facing side or between the front-line structures.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 5000.0f;
    g.metalIncome = 220.0f; g.energyIncome = 900.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.spots = {700.0f, 50.0f, 600.0f, 700.0f, 50.0f, 1100.0f,
               700.0f, 50.0f, 1700.0f, 700.0f, 50.0f, 2300.0f};
    g.units[10] = {10, 1, 1500.0f, 50.0f, 1500.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid51 = 1000;
        auto seed51 = [&](int def, float x, float z) {
            Unit u; u.id = nid51++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        const float spotZ51[4] = {600.0f, 1100.0f, 1700.0f, 2300.0f};
        for (int i = 0; i < 4; ++i) seed51(2, 700.0f, spotZ51[i]);
        seed51(3, 1600.0f, 1500.0f);
        seed51(13, 1500.0f, 1620.0f);
        for (int i = 0; i < 4; ++i) seed51(4, 1900.0f + i * 60.0f, 1300.0f);
        for (int i = 0; i < 8; ++i)
            seed51(23, 1950.0f + (i % 4) * 60.0f, 1500.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 10; ++i)
            seed51(16, 1750.0f + (i % 5) * 50.0f, 1200.0f + (i / 5) * 50.0f);
        for (int i = 0; i < 2; ++i) seed51(32, 1900.0f + i * 90.0f, 1700.0f);
        for (int i = 0; i < 7; ++i) seed51(7, 1750.0f + i * 50.0f, 1800.0f);
        for (int i = 0; i < 2; ++i) seed51(19, 1750.0f + i * 70.0f, 1900.0f);
        seed51(12, 1600.0f, 1950.0f);
        seed51(33, 1700.0f, 2050.0f);
        for (int i = 0; i < 4; ++i)
            seed51(39, 1400.0f + i * 40.0f, 1850.0f);
    }
    if (pinit(51, &cb) != 0) { std::printf("init51 failed\n"); return 1; }
    SInitEvent initEvent51{51, &cb, false};
    pevent(51, EVENT_INIT, &initEvent51);
    runFrames(51, 1800);
    pevent(51, EVENT_RELEASE, &rel);
    prelease(51);
    float fusionX51 = 1e9f;
    int fusionCount51 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def != 30) continue;
        fusionCount51++;
        fusionX51 = std::min(fusionX51, kv.second.x);
    }
    bool ok51 = g.badCommands == 0 && fusionCount51 >= 1 && fusionX51 < 1450.0f &&
                g.logText.find("axis=(1.00,0.00)") != std::string::npos;
    std::printf("heavy-band scenario: fusion=%d minX=%.0f bad=%d\n",
                fusionCount51, fusionX51, g.badCommands);
    ok = ok && ok51;

    // Scenario 52: constructor production must not starve the army. The early
    // order rhythm deliberately invests heavily in constructors (~half the
    // queue), but real combat units must still form a substantial share.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 100.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(52, &cb) != 0) { std::printf("init52 failed\n"); return 1; }
    SInitEvent initEvent52{52, &cb, false};
    pevent(52, EVENT_INIT, &initEvent52);
    runFrames(52, 3600);
    pevent(52, EVENT_RELEASE, &rel);
    prelease(52);
    int ctor52 = 0, combat52 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d == 5) ctor52++;
        if (d == 6 || d == 17 || d == 18) combat52++;
    }
    bool ok52 = g.badCommands == 0 && ctor52 >= 8 && combat52 >= 8 &&
                combat52 * 3 >= ctor52 * 2;
    std::printf("army-not-starved scenario: ctor=%d combat=%d bad=%d\n",
                ctor52, combat52, g.badCommands);
    ok = ok && ok52;

    // Scenario 53: while an enemy is near the base, factories must stop making
    // constructors and fill their queues with combat defenders.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 100.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid53 = 1000;
        auto seed53 = [&](int def, float x, float z) {
            Unit u; u.id = nid53++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed53(2, 500.0f + i * 120.0f, 520.0f + (i % 2) * 100.0f);
        seed53(3, 420.0f, 320.0f);
        seed53(13, 650.0f, 340.0f);
        for (int i = 0; i < 4; ++i) seed53(4, 800.0f + i * 70.0f, 300.0f);
        seed53(31, 1100.0f, 500.0f);
        for (int i = 0; i < 2; ++i) seed53(7, 560.0f + i * 80.0f, 600.0f);
        for (int i = 0; i < 3; ++i) seed53(16, 500.0f + i * 60.0f, 450.0f);
        for (int i = 0; i < 8; ++i)
            seed53(5, 300.0f + (i % 4) * 40.0f, 800.0f + (i / 4) * 40.0f);
        for (int i = 0; i < 6; ++i) {
            Unit foe;
            foe.id = 5300 + i; foe.def = 22;
            foe.x = 620.0f + i * 45.0f; foe.z = 620.0f + (i % 2) * 60.0f;
            foe.maxHealth = 1800.0f; foe.health = 1800.0f; foe.team = 2;
            g.enemyUnits[foe.id] = foe;
        }
    }
    if (pinit(53, &cb) != 0) { std::printf("init53 failed\n"); return 1; }
    SInitEvent initEvent53{53, &cb, false};
    pevent(53, EVENT_INIT, &initEvent53);
    runFrames(53, 900);
    pevent(53, EVENT_RELEASE, &rel);
    prelease(53);
    int ctorOrders53 = g.buildOrdersByDef[5] + g.buildOrdersByDef[39];
    int combatOrders53 = g.buildOrdersByDef[6] + g.buildOrdersByDef[17] +
                         g.buildOrdersByDef[18] + g.buildOrdersByDef[15];
    bool ok53 = g.badCommands == 0 && ctorOrders53 == 0 && combatOrders53 >= 2;
    std::printf("under-attack-production scenario: ctorOrders=%d combatOrders=%d bad=%d\n",
                ctorOrders53, combatOrders53, g.badCommands);
    ok = ok && ok53;

    // Scenario 54: home guard. A pushing army keeps a small reserve guarding a
    // base structure instead of sending every unit away.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid54 = 1000;
        auto seed54 = [&](int def, float x, float z) {
            Unit u; u.id = nid54++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed54(3, 450.0f, 300.0f);
        for (int i = 0; i < 8; ++i)
            seed54(6, 420.0f + (i % 4) * 45.0f, 430.0f + (i / 4) * 45.0f);
        Unit foe;
        foe.id = 5400; foe.def = 6; foe.x = 5000.0f; foe.z = 3600.0f;
        foe.maxHealth = 100.0f; foe.health = 100.0f; foe.team = 2;
        g.enemyUnits[5400] = foe;
    }
    if (pinit(54, &cb) != 0) { std::printf("init54 failed\n"); return 1; }
    SInitEvent initEvent54{54, &cb, false};
    pevent(54, EVENT_INIT, &initEvent54);
    runFrames(54, 600);
    pevent(54, EVENT_RELEASE, &rel);
    prelease(54);
    bool ok54 = g.badCommands == 0 && g.guardOrders >= 1 && g.fightOrders >= 1;
    std::printf("home-guard scenario: guardOrders=%d fightOrders=%d bad=%d\n",
                g.guardOrders, g.fightOrders, g.badCommands);
    ok = ok && ok54;

    // Scenario 55: coverage-driven defense. With the base core already covered
    // and an enemy near an uncovered outer extractor, the next tower goes near
    // that extractor instead of stacking another one at home.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.spots = {512.0f, 50.0f, 512.0f, 640.0f, 50.0f, 512.0f,
               512.0f, 50.0f, 640.0f, 2000.0f, 50.0f, 1104.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid55 = 1000;
        auto seed55 = [&](int def, float x, float z) {
            Unit u; u.id = nid55++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed55(3, 450.0f, 300.0f);
        seed55(13, 650.0f, 340.0f);
        seed55(16, 500.0f, 420.0f);
        seed55(31, 620.0f, 400.0f);
        seed55(12, 760.0f, 420.0f);
        for (int i = 0; i < 4; ++i) seed55(4, 700.0f + i * 60.0f, 300.0f);
        for (int i = 0; i < 4; ++i)
            seed55(23, 800.0f + (i % 2) * 70.0f, 400.0f + (i / 2) * 70.0f);
        for (int i = 0; i < 2; ++i) seed55(30, 1000.0f + i * 130.0f, 420.0f);
        for (int i = 0; i < 2; ++i) seed55(32, 1150.0f + i * 100.0f, 520.0f);
        for (int i = 0; i < 8; ++i)
            seed55(16, 480.0f + (i % 4) * 55.0f, 600.0f + (i / 4) * 55.0f);
        for (int i = 0; i < 4; ++i)
            seed55(7, 360.0f + (i % 2) * 150.0f, 420.0f + (i / 2) * 110.0f);
        seed55(2, 512.0f, 512.0f);
        seed55(2, 640.0f, 512.0f);
        seed55(2, 512.0f, 640.0f);
        seed55(2, 2000.0f, 1104.0f);
        for (int i = 0; i < 6; ++i)
            seed55(5, 304.0f + (i % 3) * 48.0f, 704.0f + (i / 3) * 48.0f);
        Unit foe;
        foe.id = 5500; foe.def = 18; foe.x = 1904.0f; foe.z = 1056.0f;
        foe.maxHealth = 180.0f; foe.health = 180.0f; foe.team = 2;
        g.enemyUnits[5500] = foe;
    }
    if (pinit(55, &cb) != 0) { std::printf("init55 failed\n"); return 1; }
    SInitEvent initEvent55{55, &cb, false};
    pevent(55, EVENT_INIT, &initEvent55);
    runFrames(55, 900);
    pevent(55, EVENT_RELEASE, &rel);
    prelease(55);
    int defense55 = 0, outerTowers55 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d != 7 && d != 59) continue;
        defense55++;
        float dx = kv.second.x - 2000.0f, dz = kv.second.z - 1104.0f;
        if (std::sqrt(dx * dx + dz * dz) <= 650.0f) outerTowers55++;
    }
    bool ok55 = g.badCommands == 0 && defense55 >= 5 && outerTowers55 >= 1;
    std::printf("defense-coverage scenario: def=%d outerTowers=%d bad=%d\n",
                defense55, outerTowers55, g.badCommands);
    ok = ok && ok55;

    // Scenario 56: opening build sequence and factory rhythm. With three
    // usable extractor spots the structure orders must follow the fresh-log
    // opening (lab, mex/solar interleave, light tower, converter, two light
    // towers, solar, light tower, solar, advanced solar...), and the first
    // bot-lab unit orders must open raider, constructor then the mixed
    // constructor/combat rhythm.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.spots = {260.0f, 50.0f, 240.0f, 420.0f, 50.0f, 360.0f,
               520.0f, 50.0f, 520.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(56, &cb) != 0) { std::printf("init56 failed\n"); return 1; }
    SInitEvent initEvent56{56, &cb, false};
    pevent(56, EVENT_INIT, &initEvent56);
    runFrames(56, 3600);
    pevent(56, EVENT_RELEASE, &rel);
    prelease(56);
    const int expectedBuild56[] = {
        2, 2, 4, 2, 4
    };
    const int expectedFactory56[] = {
        5, 6, 6, 43, 5, 6, 18, 5, 6, 6
    };
    bool buildSeqOk56 = g.buildingOrderSequence.size() >= 10;
    for (size_t i = 0; buildSeqOk56 &&
         i < sizeof(expectedBuild56) / sizeof(expectedBuild56[0]); ++i) {
        if (g.buildingOrderSequence[i] != expectedBuild56[i]) buildSeqOk56 = false;
    }
    auto hasBuild56 = [&](int def) {
        return std::find(g.buildingOrderSequence.begin(),
                         g.buildingOrderSequence.end(), def) !=
               g.buildingOrderSequence.end();
    };
    if (!hasBuild56(7) || !hasBuild56(31) || !hasBuild56(16) || !hasBuild56(12))
        buildSeqOk56 = false;
    bool factorySeqOk56 = g.factoryOrderSequence.size() >=
                          sizeof(expectedFactory56) / sizeof(expectedFactory56[0]);
    for (size_t i = 0; factorySeqOk56 &&
         i < sizeof(expectedFactory56) / sizeof(expectedFactory56[0]); ++i) {
        if (g.factoryOrderSequence[i] != expectedFactory56[i]) factorySeqOk56 = false;
    }
    bool ok56 = g.badCommands == 0 && buildSeqOk56 && factorySeqOk56 &&
                g.logText.find("opening build sequence complete") != std::string::npos;
    std::printf("opening-sequence scenario: buildSeq=%d factorySeq=%d orders=%zu units=%zu bad=%d\n",
                int(buildSeqOk56), int(factorySeqOk56),
                g.buildingOrderSequence.size(), g.factoryOrderSequence.size(),
                g.badCommands);
    ok = ok && ok56;

    // Scenario 57: opening-plan emergency preemption. A base air threat during
    // the opening pauses scheduled development steps for an AA tower instead
    // of blindly continuing the build order.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 20.0f; g.energyIncome = 120.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(57, &cb) != 0) { std::printf("init57 failed\n"); return 1; }
    SInitEvent initEvent57{57, &cb, false};
    pevent(57, EVENT_INIT, &initEvent57);
    for (int f57 = 0; f57 <= 1800; ++f57) {
        g.frame = f57;
        advanceWorld();
        if (f57 == 300) {
            Unit air;
            air.id = 5700; air.def = 20;
            air.x = 600.0f; air.y = 50.0f; air.z = 500.0f;
            air.maxHealth = 260.0f; air.health = 260.0f; air.team = 2;
            g.enemyUnits[air.id] = air;
        }
        SUpdateEvent ev{f57};
        pevent(57, EVENT_UPDATE, &ev);
    }
    pevent(57, EVENT_RELEASE, &rel);
    prelease(57);
    int aa57 = 0;
    for (auto& kv : g.units)
        if (kv.second.def == 19 || kv.second.def == 62) aa57++;
    bool ok57 = g.badCommands == 0 && aa57 >= 1 &&
                g.logText.find("opening preempted") != std::string::npos &&
                g.logText.find("build order #1:") != std::string::npos;
    std::printf("opening-preempt scenario: aa=%d preemptLog=%d bad=%d\n",
                aa57,
                int(g.logText.find("opening preempted") != std::string::npos),
                g.badCommands);
    ok = ok && ok57;

    // Scenario 58: lost-structure memory. A destroyed outer tower is remembered
    // and a replacement is placed near the old site instead of only rebuilding
    // inside the already-covered base cluster.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.spots = {256.0f, 50.0f, 608.0f, 704.0f, 50.0f, 704.0f,
               944.0f, 50.0f, 448.0f, 2000.0f, 50.0f, 1056.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid58 = 1000;
        auto seed58 = [&](int def, float x, float z) {
            Unit u; u.id = nid58++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed58(3, 450.0f, 320.0f);
        seed58(4, 700.0f, 300.0f);
        seed58(4, 760.0f, 300.0f);
        seed58(31, 620.0f, 400.0f);
        seed58(16, 500.0f, 420.0f);
        seed58(12, 780.0f, 420.0f);
        seed58(7, 300.0f, 280.0f);
        seed58(7, 360.0f, 300.0f);
        seed58(7, 550.0f, 350.0f);
        seed58(7, 620.0f, 470.0f);
        seed58(2, 256.0f, 608.0f);
        seed58(2, 704.0f, 704.0f);
        seed58(2, 944.0f, 448.0f);
        seed58(2, 2000.0f, 1056.0f);
        seed58(7, 1900.0f, 1040.0f); // outer tower that will be destroyed
        for (int i = 0; i < 4; ++i)
            seed58(5, 300.0f + i * 40.0f, 820.0f);
    }
    if (pinit(58, &cb) != 0) { std::printf("init58 failed\n"); return 1; }
    SInitEvent initEvent58{58, &cb, false};
    pevent(58, EVENT_INIT, &initEvent58);
    for (int f58 = 0; f58 <= 900; ++f58) {
        g.frame = f58;
        advanceWorld();
        if (f58 == 30) g.units.erase(1014); // the seeded outer tower id
        SUpdateEvent ev{f58};
        pevent(58, EVENT_UPDATE, &ev);
    }
    pevent(58, EVENT_RELEASE, &rel);
    prelease(58);
    int refill58 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def != 7 && kv.second.def != 59) continue;
        float dx = kv.second.x - 1900.0f, dz = kv.second.z - 1040.0f;
        if (std::sqrt(dx * dx + dz * dz) <= 520.0f) refill58++;
    }
    bool lostLog58 = g.logText.find("structure lost:") != std::string::npos;
    bool ok58 = g.badCommands == 0 && refill58 >= 1 && lostLog58;
    std::printf("lost-structure-refill scenario: outerTowers=%d lostLog=%d bad=%d\n",
                refill58, int(lostLog58), g.badCommands);
    ok = ok && ok58;

    // Scenario 59: enemy composition memory. Enemy role weight survives after
    // the unit leaves vision, so production counter-mix does not instantly
    // forget an artillery push.
    g = World{};
    setupDefs();
    g.defs[69] = {"armart", 200, 0, 18.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[69].health = 180.0f;
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(59, &cb) != 0) { std::printf("init59 failed\n"); return 1; }
    SInitEvent initEvent59{59, &cb, false};
    pevent(59, EVENT_INIT, &initEvent59);
    for (int f59 = 0; f59 <= 3000; ++f59) {
        g.frame = f59;
        advanceWorld();
        if (f59 == 0) {
            Unit enemyArt;
            enemyArt.id = 5900; enemyArt.def = 69;
            enemyArt.x = 2200.0f; enemyArt.y = 50.0f; enemyArt.z = 1500.0f;
            enemyArt.maxHealth = 180.0f; enemyArt.health = 180.0f; enemyArt.team = 2;
            g.enemyUnits[enemyArt.id] = enemyArt;
        }
        if (f59 == 300) g.enemyUnits.clear();
        SUpdateEvent ev{f59};
        pevent(59, EVENT_UPDATE, &ev);
    }
    pevent(59, EVENT_RELEASE, &rel);
    prelease(59);
    bool memoryLog59 = g.logText.find("enemy memory:") != std::string::npos &&
                       g.logText.find("artillery=") != std::string::npos;
    bool ok59 = g.badCommands == 0 && memoryLog59;
    std::printf("enemy-memory scenario: remembered=%d bad=%d\n",
                int(memoryLog59), g.badCommands);
    ok = ok && ok59;

    // Scenario 60: air strike risk hold and loss abort. Two aircraft near a
    // cluster of enemy AA towers must hold at home and return; losing a plane
    // after that extends the abort window.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed60 = [&](int id, int def, float x, float z, int team, bool enemy) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (enemy) g.enemyUnits[id] = u; else g.units[id] = u;
        };
        seed60(6010, 3, 450.0f, 320.0f, 1, false); // lab
        for (int i = 0; i < 6; ++i)
            seed60(6011 + i, 18, 420.0f + i * 35.0f, 430.0f, 1, false);
        seed60(6020, 28, 1600.0f, 1200.0f, 1, false);
        seed60(6021, 28, 1650.0f, 1220.0f, 1, false);
        seed60(6030, 19, 3400.0f, 3000.0f, 2, true);
        seed60(6031, 19, 3520.0f, 3000.0f, 2, true);
        seed60(6032, 19, 3460.0f, 3120.0f, 2, true);
    }
    if (pinit(60, &cb) != 0) { std::printf("init60 failed\n"); return 1; }
    SInitEvent initEvent60{60, &cb, false};
    pevent(60, EVENT_INIT, &initEvent60);
    for (int f60 = 0; f60 <= 1000; ++f60) {
        g.frame = f60;
        advanceWorld();
        if (f60 == 600) g.units.erase(6020);
        SUpdateEvent ev{f60};
        pevent(60, EVENT_UPDATE, &ev);
    }
    pevent(60, EVENT_RELEASE, &rel);
    prelease(60);
    bool held60 = g.logText.find("air strike held") != std::string::npos;
    bool aborted60 = g.logText.find("air strike aborted") != std::string::npos;
    bool ok60 = g.badCommands == 0 && held60 && aborted60 && g.moveOrders >= 1;
    std::printf("air-hold scenario: held=%d aborted=%d moves=%d bad=%d\n",
                int(held60), int(aborted60), g.moveOrders, g.badCommands);
    ok = ok && ok60;

    // Scenario 61: constructor-only retreat. A builder near an enemy ground
    // unit moves away while the commander is not recalled.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed61 = [&](int id, int def, float x, float z, int team, bool enemy) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (enemy) g.enemyUnits[id] = u; else g.units[id] = u;
        };
        seed61(6100, 3, 450.0f, 320.0f, 1, false);
        seed61(6110, 5, 500.0f, 500.0f, 1, false);
        seed61(6111, 5, 600.0f, 520.0f, 1, false);
        seed61(6190, 18, 750.0f, 500.0f, 2, true);
    }
    if (pinit(61, &cb) != 0) { std::printf("init61 failed\n"); return 1; }
    SInitEvent initEvent61{61, &cb, false};
    pevent(61, EVENT_INIT, &initEvent61);
    runFrames(61, 120);
    pevent(61, EVENT_RELEASE, &rel);
    prelease(61);
    bool builderFled61 = false;
    auto mt61 = g.moveTargets.find(6110);
    if (mt61 != g.moveTargets.end()) {
        float dAfter = std::sqrt((mt61->second.first - 750.0f) * (mt61->second.first - 750.0f) +
                                 (mt61->second.second - 500.0f) * (mt61->second.second - 500.0f));
        builderFled61 = dAfter > 250.0f;
    }
    bool commanderStayed61 = g.moveTargets.count(10) == 0;
    bool ok61 = g.badCommands == 0 && builderFled61 && commanderStayed61 &&
                g.logText.find("builder retreat") != std::string::npos;
    std::printf("builder-retreat scenario: fled=%d commanderStayed=%d bad=%d\n",
                int(builderFled61), int(commanderStayed61), g.badCommands);
    ok = ok && ok61;

    // Scenario 62: proportional defence dispatch. A small raid with the main
    // army nearby stays a local response; a large force on the base core
    // switches to a full recall.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed62 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed62(6200, 3, 450.0f, 320.0f, 1);
        for (int i = 0; i < 8; ++i)
            seed62(6210 + i, 18, 1800.0f + (i % 4) * 35.0f,
                   700.0f + (i / 4) * 35.0f, 1);
        seed62(6290, 18, 1900.0f, 1500.0f, 2);
    }
    if (pinit(62, &cb) != 0) { std::printf("init62 failed\n"); return 1; }
    SInitEvent initEvent62{62, &cb, false};
    pevent(62, EVENT_INIT, &initEvent62);
    for (int f62 = 0; f62 <= 900; ++f62) {
        g.frame = f62;
        advanceWorld();
        if (f62 == 450) {
            g.enemyUnits.erase(6290);
            for (int i = 0; i < 5; ++i) {
                Unit u; u.id = 6291 + i; u.def = 22;
                u.x = 700.0f + i * 45.0f; u.z = 800.0f + (i % 2) * 50.0f;
                u.maxHealth = g.defs[22].health; u.health = u.maxHealth; u.team = 2;
                g.enemyUnits[u.id] = u;
            }
        }
        SUpdateEvent ev{f62};
        pevent(62, EVENT_UPDATE, &ev);
    }
    pevent(62, EVENT_RELEASE, &rel);
    prelease(62);
    bool local62 = g.logText.find("defense dispatch: local") != std::string::npos;
    bool full62 = g.logText.find("defense dispatch: full") != std::string::npos;
    bool ok62 = g.badCommands == 0 && local62 && full62;
    std::printf("proportional-defence scenario: local=%d full=%d bad=%d\n",
                int(local62), int(full62), g.badCommands);
    ok = ok && ok62;

    // Scenario 63: under base attack queued work is retained while defenders
    // are inserted into production (no destructive queue clear).
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed63 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed63(6300, 3, 420.0f, 320.0f, 1);
        for (int i = 0; i < 3; ++i) seed63(6390 + i, 18, 620.0f + i * 45.0f, 600.0f, 2);
    }
    g.factoryQueue.push_back({6300, 5});
    g.factoryFinish[6300] = 600;
    if (pinit(63, &cb) != 0) { std::printf("init63 failed\n"); return 1; }
    SInitEvent initEvent63{63, &cb, false};
    pevent(63, EVENT_INIT, &initEvent63);
    runFrames(63, 600);
    pevent(63, EVENT_RELEASE, &rel);
    prelease(63);
    int ctorOrders63 = g.buildOrdersByDef[5] + g.buildOrdersByDef[39];
    int combatOrders63 = g.buildOrdersByDef[6] + g.buildOrdersByDef[17] +
                         g.buildOrdersByDef[18] + g.buildOrdersByDef[15];
    bool ok63 = g.badCommands == 0 && g.stopOrders == 0 &&
                combatOrders63 >= 1;
    std::printf("queue-clear scenario: stops=%d ctorOrders=%d combatOrders=%d bad=%d\n",
                g.stopOrders, ctorOrders63, combatOrders63, g.badCommands);
    ok = ok && ok63;

    // Scenario 64: radar-only contacts are not LOS targets. The same AA cluster
    // that holds an air strike when seen (scenario 60) must not trigger a
    // precision strike decision while only radar coverage exists.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.useVisionMaps = true;
    g.visionLosValue = 0;
    g.visionRadarValue = 1;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed64 = [&](int id, int def, float x, float z, int team, bool enemy) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (enemy) g.enemyUnits[id] = u; else g.units[id] = u;
        };
        seed64(6410, 3, 450.0f, 320.0f, 1, false);
        for (int i = 0; i < 6; ++i)
            seed64(6411 + i, 18, 420.0f + i * 35.0f, 430.0f, 1, false);
        seed64(6420, 28, 1600.0f, 1200.0f, 1, false);
        seed64(6421, 28, 1650.0f, 1220.0f, 1, false);
        seed64(6430, 19, 3400.0f, 3000.0f, 2, true);
        seed64(6431, 19, 3520.0f, 3000.0f, 2, true);
        seed64(6432, 19, 3460.0f, 3120.0f, 2, true);
    }
    if (pinit(64, &cb) != 0) { std::printf("init64 failed\n"); return 1; }
    SInitEvent initEvent64{64, &cb, false};
    pevent(64, EVENT_INIT, &initEvent64);
    runFrames(64, 600);
    pevent(64, EVENT_RELEASE, &rel);
    prelease(64);
    bool radarNoStrike64 = g.logText.find("air strike held") == std::string::npos;
    bool ok64 = g.badCommands == 0 && radarNoStrike64;
    std::printf("radar-contact scenario: noPrecisionStrike=%d bad=%d\n",
                int(radarNoStrike64), g.badCommands);
    ok = ok && ok64;

    // Scenario 65: remembered enemy structure. After an enemy extractor is
    // seen and then leaves vision, scouting prefers its remembered position
    // instead of falling back to an arbitrary map waypoint.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit scout;
        scout.id = 6510; scout.def = 18; scout.x = 300.0f; scout.z = 420.0f;
        scout.maxHealth = g.defs[18].health; scout.health = scout.maxHealth; scout.team = 1;
        g.units[scout.id] = scout;
    }
    if (pinit(65, &cb) != 0) { std::printf("init65 failed\n"); return 1; }
    SInitEvent initEvent65{65, &cb, false};
    pevent(65, EVENT_INIT, &initEvent65);
    for (int f65 = 0; f65 <= 660; ++f65) {
        g.frame = f65;
        advanceWorld();
        if (f65 == 0) {
            Unit mex;
            mex.id = 6590; mex.def = 2; mex.x = 3000.0f; mex.z = 2000.0f;
            mex.maxHealth = 100.0f; mex.health = 100.0f; mex.team = 2;
            g.enemyUnits[mex.id] = mex;
        }
        if (f65 == 180) g.enemyUnits.clear();
        SUpdateEvent ev{f65};
        pevent(65, EVENT_UPDATE, &ev);
    }
    pevent(65, EVENT_RELEASE, &rel);
    prelease(65);
    bool scoutMem65 = g.logText.find("scout target: remembered armmex") != std::string::npos;
    bool ok65 = g.badCommands == 0 && scoutMem65;
    std::printf("contact-memory scenario: scoutRemembered=%d bad=%d\n",
                int(scoutMem65), g.badCommands);
    ok = ok && ok65;

    // Scenario 66: crew joining. With the opening already complete and a
    // long gantry under construction, idle builders join the same site up to
    // its cost/build-time crew cap instead of starting unrelated work.
    g = World{};
    setupDefs();
    g.mapW = 8000.0f; g.mapH = 6000.0f;
    g.metalIncome = 140.0f; g.energyIncome = 1000.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.spawnOwnFrames = true;
    g.buildFramesByDef[21] = 3000;
    g.units[10] = {10, 1, 4000.0f, 50.0f, 3000.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid66 = 6600;
        auto seed66 = [&](int def, float x, float z) {
            Unit u; u.id = nid66++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed66(3, 4200.0f, 3050.0f);
        seed66(13, 4350.0f, 3080.0f);
        for (int i = 0; i < 12; ++i) seed66(4, 1000.0f + i * 55.0f, 800.0f);
        for (int i = 0; i < 12; ++i) seed66(23, 1000.0f + i * 55.0f, 1200.0f);
        for (int i = 0; i < 10; ++i) seed66(31, 1000.0f + i * 55.0f, 1600.0f);
        for (int i = 0; i < 12; ++i) seed66(16, 1000.0f + i * 55.0f, 2000.0f);
        for (int i = 0; i < 10; ++i) seed66(7, 1000.0f + i * 55.0f, 2400.0f);
        seed66(12, 1000.0f, 2800.0f);
        seed66(19, 500.0f, 500.0f);
        seed66(19, 600.0f, 500.0f);
        for (int i = 0; i < 2; ++i) seed66(30, 1000.0f + i * 90.0f, 3200.0f);
        for (int i = 0; i < 4; ++i) seed66(2, 1800.0f + i * 100.0f, 3600.0f);
        for (int i = 0; i < 8; ++i) seed66(39, 3800.0f + i * 35.0f, 3250.0f + (i % 2) * 35.0f);
    }
    if (pinit(66, &cb) != 0) { std::printf("init66 failed\n"); return 1; }
    SInitEvent initEvent66{66, &cb, false};
    pevent(66, EVENT_INIT, &initEvent66);
    runFrames(66, 120);
    pevent(66, EVENT_RELEASE, &rel);
    prelease(66);
    bool crew66 = g.logText.find("crew join:") != std::string::npos;
    bool ok66 = g.badCommands == 0 && crew66;
    std::printf("crew-join scenario: joined=%d bad=%d\n",
                int(crew66), g.badCommands);
    ok = ok && ok66;

    // Scenario 67: constructor escort. A far builder with a nearby visible
    // enemy gets a nearby raider guarding it; when the threat leaves, the
    // escort is released.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed67 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed67(6700, 3, 450.0f, 320.0f, 1);
        seed67(6710, 5, 2800.0f, 2200.0f, 1);
        seed67(6711, 6, 2700.0f, 2100.0f, 1);
        seed67(6790, 18, 3900.0f, 2900.0f, 2);
    }
    if (pinit(67, &cb) != 0) { std::printf("init67 failed\n"); return 1; }
    SInitEvent initEvent67{67, &cb, false};
    pevent(67, EVENT_INIT, &initEvent67);
    for (int f67 = 0; f67 <= 360; ++f67) {
        g.frame = f67;
        advanceWorld();
        if (f67 == 180) g.enemyUnits.clear();
        SUpdateEvent ev{f67};
        pevent(67, EVENT_UPDATE, &ev);
    }
    pevent(67, EVENT_RELEASE, &rel);
    prelease(67);
    bool escortAssigned67 = g.logText.find("escort assigned") != std::string::npos;
    bool ok67 = g.badCommands == 0 && escortAssigned67 &&
                g.guardOrders >= 1 && g.stopOrders >= 1;
    std::printf("builder-escort scenario: assigned=%d guards=%d stops=%d bad=%d\n",
                int(escortAssigned67), g.guardOrders, g.stopOrders, g.badCommands);
    ok = ok && ok67;

    // Scenario 68: fight ledger calibration. While own and LOS enemy combat
    // units are engaged, enemy health falls much faster than own health; after
    // disengaging, the ledger records the exchange and lowers the attack
    // retreat ratio in bounded steps.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed68 = [&](int id, int def, float x, float z, int team, float hp) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = hp; u.health = hp; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed68(6810, 6, 900.0f, 620.0f, 1, 600.0f);
        seed68(6811, 6, 960.0f, 650.0f, 1, 600.0f);
        seed68(6890, 18, 1150.0f, 720.0f, 2, 5000.0f);
    }
    if (pinit(68, &cb) != 0) { std::printf("init68 failed\n"); return 1; }
    SInitEvent initEvent68{68, &cb, false};
    pevent(68, EVENT_INIT, &initEvent68);
    for (int f68 = 0; f68 <= 1260; ++f68) {
        g.frame = f68;
        advanceWorld();
        if (f68 <= 600) {
            for (int id : {6810, 6811}) {
                auto it = g.units.find(id);
                if (it != g.units.end()) it->second.health -= 0.3f;
            }
            auto eit = g.enemyUnits.find(6890);
            if (eit != g.enemyUnits.end()) eit->second.health -= 5.0f;
        }
        if (f68 == 601) g.enemyUnits.clear();
        SUpdateEvent ev{f68};
        pevent(68, EVENT_UPDATE, &ev);
    }
    pevent(68, EVENT_RELEASE, &rel);
    prelease(68);
    bool ledger68 = g.logText.find("fight ledger:") != std::string::npos &&
                    g.logText.find("threshold=") != std::string::npos;
    bool ok68 = g.badCommands == 0 && ledger68;
    std::printf("fight-ledger scenario: logged=%d bad=%d\n",
                int(ledger68), g.badCommands);
    ok = ok && ok68;

    // Scenario 69: focus target priority. A visible armed defender slightly
    // farther away must be focused before a closer unarmed structure.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4000.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    for (int i = 0; i < 4; ++i) {
        Unit u;
        u.id = 690 + i; u.def = 6;
        u.x = 830.0f + i * 20.0f; u.y = 50.0f; u.z = 610.0f;
        u.maxHealth = 100.0f; u.health = 100.0f; u.team = 1;
        g.units[u.id] = u;
    }
    {
        Unit armed;
        armed.id = 6991; armed.def = 19; armed.x = 5000.0f; armed.y = 50.0f;
        armed.z = 3000.0f; armed.maxHealth = 220.0f; armed.health = 220.0f; armed.team = 2;
        g.enemyUnits[armed.id] = armed;
        Unit unarmed;
        unarmed.id = 6992; unarmed.def = 4; unarmed.x = 4970.0f; unarmed.y = 50.0f;
        unarmed.z = 3000.0f; unarmed.maxHealth = 100.0f; unarmed.health = 100.0f; unarmed.team = 2;
        g.enemyUnits[unarmed.id] = unarmed;
    }
    if (pinit(69, &cb) != 0) { std::printf("init69 failed\n"); return 1; }
    SInitEvent initEvent69{69, &cb, false};
    pevent(69, EVENT_INIT, &initEvent69);
    runFrames(69, 240);
    pevent(69, EVENT_RELEASE, &rel);
    prelease(69);
    int armedHits69 = 0, unarmedHits69 = 0;
    auto a69 = g.attackTargetCounts.find(6991);
    if (a69 != g.attackTargetCounts.end()) armedHits69 = a69->second;
    auto u69 = g.attackTargetCounts.find(6992);
    if (u69 != g.attackTargetCounts.end()) unarmedHits69 = u69->second;
    bool ok69 = g.badCommands == 0 && armedHits69 >= 1 &&
                armedHits69 > unarmedHits69;
    std::printf("target-priority scenario: armedHits=%d unarmedHits=%d bad=%d\n",
                armedHits69, unarmedHits69, g.badCommands);
    ok = ok && ok69;

    // Scenario 70: squad role ownership. A permanent visible threat near a far
    // builder keeps one raider as its escort; periodic army role logs must
    // report exactly one escort role for it.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed70 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed70(7000, 3, 450.0f, 320.0f, 1);
        seed70(7010, 5, 2800.0f, 2200.0f, 1);
        seed70(7011, 6, 2700.0f, 2100.0f, 1);
        seed70(7090, 18, 3900.0f, 2900.0f, 2);
    }
    if (pinit(70, &cb) != 0) { std::printf("init70 failed\n"); return 1; }
    SInitEvent initEvent70{70, &cb, false};
    pevent(70, EVENT_INIT, &initEvent70);
    runFrames(70, 1000);
    pevent(70, EVENT_RELEASE, &rel);
    prelease(70);
    bool roles70 = g.logText.find("escort=1") != std::string::npos &&
                   g.logText.find("army roles:") != std::string::npos;
    bool ok70 = g.badCommands == 0 && roles70;
    std::printf("role-ownership scenario: escortRoleLogged=%d bad=%d\n",
                int(roles70), g.badCommands);
    ok = ok && ok70;

    // Scenario 71: spend split responds to bank fill. The same economy with a
    // nearly full metal bank must log higher builder/army production demand
    // than the same economy running with a low bank.
    auto runSpendBank = [&](float metalCur, float& buildNeed, float& armyNeed,
                            bool& logged, int& bad) {
        g = World{};
        setupDefs();
        g.mapW = 6000.0f; g.mapH = 4200.0f;
        g.metalIncome = 80.0f; g.energyIncome = 300.0f;
        g.metalCurrent = metalCur; g.energyCurrent = 900.0f;
        g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
        {
            Unit lab; lab.id = 7100; lab.def = 3; lab.x = 450.0f; lab.z = 320.0f;
            lab.maxHealth = g.defs[3].health; lab.health = lab.maxHealth; lab.team = 1;
            g.units[lab.id] = lab;
            Unit pw; pw.id = 7101; pw.def = 4; pw.x = 300.0f; pw.z = 450.0f;
            pw.maxHealth = g.defs[4].health; pw.health = pw.maxHealth; pw.team = 1;
            g.units[pw.id] = pw;
        }
        if (pinit(71, &cb) != 0) { logged = false; bad = 1; return; }
        SInitEvent evInit{71, &cb, false};
        pevent(71, EVENT_INIT, &evInit);
        runFrames(71, 720);
        pevent(71, EVENT_RELEASE, &rel);
        prelease(71);
        buildNeed = lastLogFloat("buildNeed=");
        armyNeed = lastLogFloat("armyNeed=");
        logged = g.logText.find("production targets:") != std::string::npos;
        bad = g.badCommands;
    };
    float bankLowB = -1.0f, bankLowA = -1.0f, bankHighB = -1.0f, bankHighA = -1.0f;
    bool bankLowLog = false, bankHighLog = false;
    int bankLowBad = 0, bankHighBad = 0;
    runSpendBank(100.0f, bankLowB, bankLowA, bankLowLog, bankLowBad);
    runSpendBank(900.0f, bankHighB, bankHighA, bankHighLog, bankHighBad);
    bool ok71 = bankLowLog && bankHighLog && bankLowBad == 0 && bankHighBad == 0 &&
                bankHighB > bankLowB + 0.15f &&
                bankHighA > bankLowA + 0.15f;
    std::printf("spend-bank scenario: lowB=%.2f highB=%.2f lowA=%.2f highA=%.2f bad=%d/%d\n",
                bankLowB, bankHighB, bankLowA, bankHighA, bankLowBad, bankHighBad);
    ok = ok && ok71;

    // Scenario 72: threat pressure in the spend profile. A strong visible
    // enemy force near home must raise army demand and lower builder demand
    // compared with an otherwise identical quiet base.
    auto runSpendThreat = [&](bool withEnemies, float& buildNeed, float& armyNeed,
                              bool& logged, int& bad) {
        g = World{};
        setupDefs();
        g.mapW = 6000.0f; g.mapH = 4200.0f;
        g.metalIncome = 80.0f; g.energyIncome = 300.0f;
        g.metalCurrent = 200.0f; g.energyCurrent = 900.0f;
        g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
        {
            Unit lab; lab.id = 7200; lab.def = 3; lab.x = 450.0f; lab.z = 320.0f;
            lab.maxHealth = g.defs[3].health; lab.health = lab.maxHealth; lab.team = 1;
            g.units[lab.id] = lab;
            Unit pw; pw.id = 7201; pw.def = 4; pw.x = 300.0f; pw.z = 450.0f;
            pw.maxHealth = g.defs[4].health; pw.health = pw.maxHealth; pw.team = 1;
            g.units[pw.id] = pw;
            if (withEnemies) {
                for (int i = 0; i < 6; ++i) {
                    Unit foe; foe.id = 7290 + i; foe.def = 18;
                    foe.x = 620.0f + i * 40.0f; foe.z = 600.0f;
                    foe.maxHealth = g.defs[18].health; foe.health = foe.maxHealth;
                    foe.team = 2;
                    g.enemyUnits[foe.id] = foe;
                }
            }
        }
        if (pinit(72, &cb) != 0) { logged = false; bad = 1; return; }
        SInitEvent evInit{72, &cb, false};
        pevent(72, EVENT_INIT, &evInit);
        runFrames(72, 720);
        pevent(72, EVENT_RELEASE, &rel);
        prelease(72);
        buildNeed = minLogFloat("buildNeed=");
        armyNeed = maxLogFloat("armyNeed=");
        logged = g.logText.find("production targets:") != std::string::npos;
        bad = g.badCommands;
    };
    float calmB = -1.0f, calmA = -1.0f, threatB = -1.0f, threatA = -1.0f;
    bool calmLog = false, threatLog = false;
    int calmBad = 0, threatBad = 0;
    runSpendThreat(false, calmB, calmA, calmLog, calmBad);
    runSpendThreat(true, threatB, threatA, threatLog, threatBad);
    bool ok72 = calmLog && threatLog && calmBad == 0 && threatBad == 0 &&
                threatA > calmA + 0.08f && threatB < calmB - 0.08f;
    std::printf("spend-threat scenario: calmB=%.2f threatB=%.2f calmA=%.2f threatA=%.2f bad=%d/%d\n",
                calmB, threatB, calmA, threatA, calmBad, threatBad);
    ok = ok && ok72;

    // Scenario 73: layered defence lane. A visible enemy force to the east
    // produces a logged approach lane and forward towers biased that way.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 140.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed73 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed73(7300, 3, 450.0f, 320.0f, 1);
        for (int i = 0; i < 6; ++i)
            seed73(7390 + i, 18, 2600.0f + (i % 3) * 40.0f,
                   1200.0f + (i / 3) * 40.0f, 2);
    }
    if (pinit(73, &cb) != 0) { std::printf("init73 failed\n"); return 1; }
    SInitEvent initEvent73{73, &cb, false};
    pevent(73, EVENT_INIT, &initEvent73);
    runFrames(73, 1800);
    pevent(73, EVENT_RELEASE, &rel);
    prelease(73);
    bool lane73 = g.logText.find("defense lane:") != std::string::npos;
    int towers73 = 0;
    float maxTowerX73 = 0.0f;
    for (auto& kv : g.units) {
        if (kv.second.def == 7 || kv.second.def == 59) {
            towers73++;
            maxTowerX73 = std::max(maxTowerX73, kv.second.x);
        }
    }
    bool ok73 = g.badCommands == 0 && lane73 && towers73 >= 5 &&
                maxTowerX73 > 400.0f;
    std::printf("defense-lane scenario: lane=%d towers=%d maxX=%.0f bad=%d\n",
                int(lane73), towers73, maxTowerX73, g.badCommands);
    ok = ok && ok73;

    // Scenario 74: strategic nuke targeting discounts anti-nuke-covered
    // clusters. Cluster A is larger but guarded by an anti-nuke; cluster B
    // has no cover and must be selected instead.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit silo;
        silo.id = 7400; silo.def = 37; silo.x = 500.0f; silo.y = 50.0f; silo.z = 320.0f;
        silo.maxHealth = g.defs[37].health; silo.health = silo.maxHealth; silo.team = 1;
        silo.stockpile = 1;
        g.units[silo.id] = silo;
        auto seed74 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed74(7440 + i, 18, 4000.0f + (i % 2) * 40.0f,
                   3000.0f + (i / 2) * 40.0f, 2);
        seed74(7490, 36, 4020.0f, 3000.0f, 2); // enemy anti-nuke near cluster A
        for (int i = 0; i < 5; ++i)
            seed74(7450 + i, 18, 3000.0f + (i % 3) * 40.0f,
                   1800.0f + (i / 3) * 40.0f, 2);
    }
    if (pinit(74, &cb) != 0) { std::printf("init74 failed\n"); return 1; }
    SInitEvent initEvent74{74, &cb, false};
    pevent(74, EVENT_INIT, &initEvent74);
    runFrames(74, 180);
    pevent(74, EVENT_RELEASE, &rel);
    prelease(74);
    bool targetB74 = false;
    auto at74 = g.attackAreaTargets.find(7400);
    if (at74 != g.attackAreaTargets.end()) {
        float dA = std::sqrt((at74->second.first - 4000.0f) * (at74->second.first - 4000.0f) +
                             (at74->second.second - 3000.0f) * (at74->second.second - 3000.0f));
        float dB = std::sqrt((at74->second.first - 3000.0f) * (at74->second.first - 3000.0f) +
                             (at74->second.second - 1800.0f) * (at74->second.second - 1800.0f));
        targetB74 = dB < 350.0f && dA > 700.0f;
    }
    bool ok74 = g.badCommands == 0 && g.launchOrders >= 1 && targetB74 &&
                g.logText.find("strategic target: nuke") != std::string::npos;
    std::printf("strategic-target scenario: launched=%d pickedB=%d bad=%d\n",
                g.launchOrders, int(targetB74), g.badCommands);
    ok = ok && ok74;

    // Scenario 75: fighter intercept. AA-capable fighters engage a visible
    // enemy aircraft near home with an attack-unit order and log it.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed75 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed75(7500, 3, 450.0f, 320.0f, 1);
        seed75(7510, 26, 900.0f, 600.0f, 1);
        seed75(7511, 26, 940.0f, 620.0f, 1);
        seed75(7512, 28, 900.0f, 700.0f, 1);
        seed75(7590, 20, 1500.0f, 1100.0f, 2);
    }
    if (pinit(75, &cb) != 0) { std::printf("init75 failed\n"); return 1; }
    SInitEvent initEvent75{75, &cb, false};
    pevent(75, EVENT_INIT, &initEvent75);
    runFrames(75, 180);
    pevent(75, EVENT_RELEASE, &rel);
    prelease(75);
    int hits75 = 0;
    auto a75 = g.attackTargetCounts.find(7590);
    if (a75 != g.attackTargetCounts.end()) hits75 = a75->second;
    bool ok75 = g.badCommands == 0 && hits75 >= 1 &&
                g.logText.find("air intercept:") != std::string::npos;
    std::printf("air-intercept scenario: hits=%d bad=%d\n", hits75, g.badCommands);
    ok = ok && ok75;

    // Scenario 76: measurement cleanup. The end-of-game metrics line reports
    // separated structure/factory order counts, peaks and lifetime tick cost,
    // and the perf slice line includes the collection stage total.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(76, &cb) != 0) { std::printf("init76 failed\n"); return 1; }
    SInitEvent initEvent76{76, &cb, false};
    pevent(76, EVENT_INIT, &initEvent76);
    runFrames(76, 900);
    pevent(76, EVENT_RELEASE, &rel);
    prelease(76);
    bool metricsLine76 = g.logText.find("KorgAI: metrics team=1") != std::string::npos;
    bool perfSlice76 = g.logText.find("perf slice avgMs collectMs=") != std::string::npos &&
                       g.logText.find("totalMs=") != std::string::npos &&
                       g.logText.find("mode=") != std::string::npos &&
                       g.logText.find("placeCells=") != std::string::npos;
    float structureOrders76 = lastLogFloat("structureOrders=");
    float peakUnits76 = lastLogFloat("peakUnits=");
    float ticks76 = lastLogFloat("ticks=");
    float losses76 = lastLogFloat("losses=");
    bool ok76 = g.badCommands == 0 && metricsLine76 && perfSlice76 &&
                structureOrders76 >= 1.0f && peakUnits76 >= 2.0f &&
                ticks76 >= 1.0f && losses76 == 0.0f;
    std::printf("metrics-cleanup scenario: line=%d slice=%d structOrders=%.0f peakUnits=%.0f ticks=%.0f losses=%.0f bad=%d\n",
                int(metricsLine76), int(perfSlice76), structureOrders76,
                peakUnits76, ticks76, losses76, g.badCommands);
    ok = ok && ok76;

    // Scenario 77: shield network. Shield-generator callback discovery must
    // produce a front-oriented shield covering base value, log the placement,
    // and add a second shield only where additional buildings remain uncovered.
    g = World{};
    setupDefs();
    g.defs[69] = {"armart", 200, 0, 18.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[69].health = 180.0f;
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 260.0f; g.energyIncome = 1000.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid77 = 7700;
        auto seed77 = [&](int def, float x, float z) {
            Unit u; u.id = nid77++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed77(3, 500.0f, 300.0f);
        seed77(13, 750.0f, 320.0f);
        for (int i = 0; i < 4; ++i)
            seed77(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 8; ++i)
            seed77(4, 1000.0f + (i % 4) * 70.0f, 400.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 5; ++i)
            seed77(31, 1250.0f + (i % 3) * 70.0f, 450.0f + (i / 3) * 70.0f);
        for (int i = 0; i < 12; ++i)
            seed77(16, 1450.0f + (i % 4) * 55.0f, 650.0f + (i / 4) * 55.0f);
        for (int i = 0; i < 11; ++i)
            seed77(23, 1650.0f + (i % 4) * 70.0f, 950.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 9; ++i)
            seed77(7, 700.0f + (i % 3) * 80.0f, 1000.0f + (i / 3) * 80.0f);
        seed77(12, 550.0f, 500.0f);
        seed77(30, 900.0f, 1250.0f);
        for (int i = 0; i < 4; ++i)
            seed77(39, 300.0f + i * 80.0f, 800.0f);
        for (int i = 0; i < 2; ++i)
            seed77(5, 300.0f + i * 60.0f, 1150.0f);
        // Enemy artillery to the east activates the shield requirement and
        // gives the approach vector a clear eastward direction.
        Unit art;
        art.id = 7790; art.def = 69; art.x = 3400.0f; art.y = 50.0f; art.z = 2200.0f;
        art.maxHealth = g.defs[69].health; art.health = art.maxHealth; art.team = 2;
        g.enemyUnits[art.id] = art;
    }
    if (pinit(77, &cb) != 0) { std::printf("init77 failed\n"); return 1; }
    SInitEvent initEvent77{77, &cb, false};
    pevent(77, EVENT_INIT, &initEvent77);
    runFrames(77, 1800);
    pevent(77, EVENT_RELEASE, &rel);
    prelease(77);
    int shields77 = 0;
    float maxShieldX77 = 0.0f;
    for (auto& kv : g.units) {
        if (kv.second.def == 70) {
            shields77++;
            maxShieldX77 = std::max(maxShieldX77, kv.second.x);
        }
    }
    bool shieldLog77 = g.logText.find("shield placement:") != std::string::npos;
    bool ok77 = g.badCommands == 0 && shields77 >= 1 && shieldLog77 &&
                maxShieldX77 > 500.0f;
    std::printf("shield-network scenario: shields=%d maxX=%.0f logged=%d bad=%d\n",
                shields77, maxShieldX77, int(shieldLog77), g.badCommands);
    ok = ok && ok77;

    // Scenario 78: T2/T3 defence tiers. With T2 tech, income and many existing
    // light towers, the next ground and AA tower choices escalate to the
    // detected elite static tiers and log the selection.
    g = World{};
    setupDefs();
    g.defs[69] = {"armart", 200, 0, 18.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[69].health = 180.0f;
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 260.0f; g.energyIncome = 1500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid78 = 7800;
        auto seed78 = [&](int def, float x, float z, int team = 1) {
            Unit u; u.id = nid78++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[u.id] = u; else g.enemyUnits[u.id] = u;
        };
        seed78(3, 450.0f, 300.0f);
        seed78(13, 700.0f, 320.0f);
        for (int i = 0; i < 2; ++i) seed78(3, 950.0f + i * 120.0f, 300.0f);
        for (int i = 0; i < 4; ++i)
            seed78(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 8; ++i)
            seed78(4, 1100.0f + (i % 4) * 70.0f, 450.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 5; ++i)
            seed78(31, 1350.0f + (i % 3) * 70.0f, 500.0f + (i / 3) * 70.0f);
        for (int i = 0; i < 12; ++i)
            seed78(16, 1550.0f + (i % 4) * 55.0f, 700.0f + (i / 4) * 55.0f);
        for (int i = 0; i < 11; ++i)
            seed78(23, 1750.0f + (i % 4) * 70.0f, 1000.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 9; ++i)
            seed78(7, 750.0f + (i % 3) * 80.0f, 1050.0f + (i / 3) * 80.0f);
        for (int i = 0; i < 4; ++i)
            seed78(19, 550.0f + (i % 2) * 70.0f, 600.0f + (i / 2) * 70.0f);
        seed78(12, 550.0f, 500.0f);
        seed78(30, 900.0f, 1300.0f);
        for (int i = 0; i < 4; ++i)
            seed78(39, 300.0f + i * 80.0f, 800.0f);
        for (int i = 0; i < 4; ++i)
            seed78(5, 300.0f + i * 60.0f, 1150.0f);
        seed78(69, 3400.0f, 2200.0f, 2);
        for (int i = 0; i < 3; ++i)
            seed78(26, 1300.0f + i * 60.0f, 1300.0f + (i % 2) * 60.0f, 2);
    }
    if (pinit(78, &cb) != 0) { std::printf("init78 failed\n"); return 1; }
    SInitEvent initEvent78{78, &cb, false};
    pevent(78, EVENT_INIT, &initEvent78);
    runFrames(78, 1800);
    pevent(78, EVENT_RELEASE, &rel);
    prelease(78);
    int eliteDef78 = 0, eliteAA78 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def == 71) eliteDef78++;
        if (kv.second.def == 72) eliteAA78++;
    }
    bool tierLog78 = g.logText.find("defense tier: elite") != std::string::npos;
    bool ok78 = g.badCommands == 0 && eliteDef78 >= 1 && eliteAA78 >= 1 &&
                tierLog78;
    std::printf("defense-tiers scenario: eliteGround=%d eliteAA=%d logged=%d bad=%d\n",
                eliteDef78, eliteAA78, int(tierLog78), g.badCommands);
    ok = ok && ok78;

    // Scenario 79: allied defense support. With our own base quiet and the
    // main wave not attacking, a visible enemy attacking a nearby ally
    // structure draws a small support element and logs ally defense.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit u;
        u.id = 7901; u.def = 3; u.x = 3300.0f; u.y = 50.0f; u.z = 2000.0f;
        u.maxHealth = g.defs[3].health; u.health = u.maxHealth; u.team = 0;
        g.allyUnits[7901] = u; // allied AI base
    }
    {
        auto seed79 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed79(7910, 6, 800.0f, 600.0f, 1);
        seed79(7911, 6, 850.0f, 630.0f, 1);
        seed79(7990, 18, 3420.0f, 2070.0f, 2);
    }
    if (pinit(79, &cb) != 0) { std::printf("init79 failed\n"); return 1; }
    SInitEvent initEvent79{79, &cb, false};
    pevent(79, EVENT_INIT, &initEvent79);
    runFrames(79, 360);
    pevent(79, EVENT_RELEASE, &rel);
    prelease(79);
    bool allyLog79 = g.logText.find("ally defense:") != std::string::npos;
    bool sent79 = false;
    for (auto& kv : g.fightTargets) {
        if (kv.first != 7910 && kv.first != 7911) continue;
        float d = std::sqrt((kv.second.first - 3420.0f) * (kv.second.first - 3420.0f) +
                            (kv.second.second - 2070.0f) * (kv.second.second - 2070.0f));
        if (d < 250.0f) sent79 = true;
    }
    bool ok79 = g.badCommands == 0 && allyLog79 && sent79;
    std::printf("ally-defense scenario: logged=%d sent=%d bad=%d\n",
                int(allyLog79), int(sent79), g.badCommands);
    ok = ok && ok79;

    // Scenario 80: naval group targeting. A water-only combat ship must fight
    // a visible enemy ship in the water and log the naval group, instead of
    // receiving a land-army target.
    g = World{};
    setupDefs();
    g.mapW = 5000.0f; g.mapH = 3600.0f;
    g.hasWater = true; g.waterStartX = 900.0f;
    g.metalIncome = 120.0f; g.energyIncome = 600.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit yard;
        yard.id = 8000; yard.def = 40; yard.x = 1500.0f; yard.y = -50.0f; yard.z = 1500.0f;
        yard.maxHealth = g.defs[40].health; yard.health = yard.maxHealth; yard.team = 1;
        g.units[yard.id] = yard;
        Unit foeShip;
        foeShip.id = 8090; foeShip.def = 41; foeShip.x = 3000.0f; foeShip.y = -50.0f;
        foeShip.z = 1500.0f; foeShip.maxHealth = g.defs[41].health;
        foeShip.health = foeShip.maxHealth; foeShip.team = 2;
        g.enemyUnits[foeShip.id] = foeShip;
    }
    if (pinit(80, &cb) != 0) { std::printf("init80 failed\n"); return 1; }
    SInitEvent initEvent80{80, &cb, false};
    pevent(80, EVENT_INIT, &initEvent80);
    runFrames(80, 1200);
    pevent(80, EVENT_RELEASE, &rel);
    prelease(80);
    bool navalLog80 = g.logText.find("naval group:") != std::string::npos;
    bool ship81 = false;
    for (auto& kv : g.units) {
        if (kv.second.def != 41 && kv.second.def != 42) continue;
        auto ft = g.fightTargets.find(kv.second.id);
        if (ft == g.fightTargets.end()) continue;
        float d = std::sqrt((ft->second.first - 3000.0f) * (ft->second.first - 3000.0f) +
                            (ft->second.second - 1500.0f) * (ft->second.second - 1500.0f));
        if (d < 350.0f && ft->second.first > 900.0f) ship81 = true;
    }
    bool ok80 = g.badCommands == 0 && navalLog80 && ship81;
    std::printf("naval-group scenario: logged=%d targeted=%d bad=%d\n",
                int(navalLog80), int(ship81), g.badCommands);
    ok = ok && ok80;

    // Scenario 81: range-aware stand-off. A long-range artillery unit gets a
    // fight destination held away from the target while melee units close in.
    g = World{};
    setupDefs();
    g.defs[69] = {"armart", 200, 0, 18.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[69].health = 180.0f;
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.useVisionMaps = true;
    g.visionLosValue = 0;
    g.visionRadarValue = 1;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed81 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed81(8110, 69, 900.0f, 700.0f, 1);
        for (int i = 0; i < 4; ++i)
            seed81(8111 + i, 6, 800.0f + i * 25.0f, 620.0f, 1);
        seed81(8190, 18, 3600.0f, 2400.0f, 2);
    }
    if (pinit(81, &cb) != 0) { std::printf("init81 failed\n"); return 1; }
    SInitEvent initEvent81{81, &cb, false};
    pevent(81, EVENT_INIT, &initEvent81);
    runFrames(81, 360);
    pevent(81, EVENT_RELEASE, &rel);
    prelease(81);
    float artDist81 = -1.0f, meleeDist81 = 1e9f;
    const float goalX = 3000.0f, goalZ = 2250.0f;
    auto at81 = g.fightTargets.find(8110);
    if (at81 != g.fightTargets.end()) {
        artDist81 = std::sqrt((at81->second.first - goalX) * (at81->second.first - goalX) +
                              (at81->second.second - goalZ) * (at81->second.second - goalZ));
    }
    for (int i = 0; i < 4; ++i) {
        auto mt = g.fightTargets.find(8111 + i);
        if (mt == g.fightTargets.end()) continue;
        float d = std::sqrt((mt->second.first - goalX) * (mt->second.first - goalX) +
                            (mt->second.second - goalZ) * (mt->second.second - goalZ));
        meleeDist81 = std::min(meleeDist81, d);
    }
    bool ok81 = g.badCommands == 0 && artDist81 >= 100.0f &&
                artDist81 <= 900.0f && meleeDist81 < artDist81;
    std::printf("artillery-standoff scenario: artDist=%.0f meleeDist=%.0f bad=%d\n",
                artDist81, meleeDist81, g.badCommands);
    ok = ok && ok81;

    // Scenario 82: anti-nuke coverage placement. With an enemy nuke silo
    // visible, the AI builds an anti-nuke system covering a high-value base
    // building and logs its placement anchor/radius.
    g = World{};
    setupDefs();
    g.defs[69] = {"armart", 200, 0, 18.0f, false, true, 0, 0, 0, 0, 500, 0, {}};
    g.defs[69].health = 180.0f;
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 260.0f; g.energyIncome = 1500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid82 = 8200;
        auto seed82 = [&](int def, float x, float z, int team = 1) {
            Unit u; u.id = nid82++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[u.id] = u; else g.enemyUnits[u.id] = u;
        };
        seed82(3, 450.0f, 300.0f);
        seed82(13, 700.0f, 320.0f);
        for (int i = 0; i < 4; ++i)
            seed82(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 8; ++i)
            seed82(4, 1100.0f + (i % 4) * 70.0f, 450.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 5; ++i)
            seed82(31, 1350.0f + (i % 3) * 70.0f, 500.0f + (i / 3) * 70.0f);
        for (int i = 0; i < 12; ++i)
            seed82(16, 1550.0f + (i % 4) * 55.0f, 700.0f + (i / 4) * 55.0f);
        for (int i = 0; i < 11; ++i)
            seed82(23, 1750.0f + (i % 4) * 70.0f, 1000.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 9; ++i)
            seed82(7, 750.0f + (i % 3) * 80.0f, 1050.0f + (i / 3) * 80.0f);
        seed82(12, 550.0f, 500.0f);
        seed82(30, 900.0f, 1300.0f);
        for (int i = 0; i < 4; ++i)
            seed82(39, 300.0f + i * 80.0f, 800.0f);
        for (int i = 0; i < 4; ++i)
            seed82(5, 300.0f + i * 60.0f, 1150.0f);
        // Visible enemy silo triggers anti-nuke demand; enemy artillery gives
        // no own-base danger at this distance but keeps threat memory active.
        seed82(37, 3400.0f, 2200.0f, 2);
        seed82(69, 3600.0f, 2200.0f, 2);
    }
    if (pinit(82, &cb) != 0) { std::printf("init82 failed\n"); return 1; }
    SInitEvent initEvent82{82, &cb, false};
    pevent(82, EVENT_INIT, &initEvent82);
    runFrames(82, 1800);
    pevent(82, EVENT_RELEASE, &rel);
    prelease(82);
    int anti82 = 0;
    for (auto& kv : g.units) if (kv.second.def == 36) anti82++;
    bool antiLog82 = g.logText.find("antinuke placement:") != std::string::npos;
    bool ok82 = g.badCommands == 0 && anti82 >= 1 && antiLog82;
    std::printf("antinuke-coverage scenario: systems=%d logged=%d bad=%d\n",
                anti82, int(antiLog82), g.badCommands);
    ok = ok && ok82;

    // Scenario 83: nuke saturation. With two ready silos against one enemy
    // anti-nuke, the larger covered cluster is worth saturating instead of
    // avoiding it for the smaller unguarded cluster.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seedSil = [&](int id, float x, float z) {
            Unit silo;
            silo.id = id; silo.def = 37; silo.x = x; silo.y = 50.0f; silo.z = z;
            silo.maxHealth = g.defs[37].health; silo.health = silo.maxHealth;
            silo.team = 1; silo.stockpile = 1;
            g.units[silo.id] = silo;
        };
        seedSil(8300, 500.0f, 300.0f);
        seedSil(8301, 560.0f, 300.0f);
        auto seed83 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed83(8340 + i, 18, 4000.0f + (i % 2) * 40.0f,
                   3000.0f + (i / 2) * 40.0f, 2);
        seed83(8390, 36, 4020.0f, 3000.0f, 2);
        for (int i = 0; i < 5; ++i)
            seed83(8350 + i, 18, 3000.0f + (i % 3) * 40.0f,
                   1800.0f + (i / 3) * 40.0f, 2);
    }
    if (pinit(83, &cb) != 0) { std::printf("init83 failed\n"); return 1; }
    SInitEvent initEvent83{83, &cb, false};
    pevent(83, EVENT_INIT, &initEvent83);
    runFrames(83, 180);
    pevent(83, EVENT_RELEASE, &rel);
    prelease(83);
    int atA83 = 0;
    for (int sid : {8300, 8301}) {
        auto at = g.attackAreaTargets.find(sid);
        if (at == g.attackAreaTargets.end()) continue;
        float dA = std::sqrt((at->second.first - 4000.0f) * (at->second.first - 4000.0f) +
                             (at->second.second - 3000.0f) * (at->second.second - 3000.0f));
        if (dA < 350.0f) atA83++;
    }
    bool ok83 = g.badCommands == 0 && g.launchOrders >= 2 && atA83 == 2 &&
                g.logText.find("strategic target: nuke") != std::string::npos;
    std::printf("nuke-saturation scenario: launches=%d atA=%d bad=%d\n",
                g.launchOrders, atA83, g.badCommands);
    ok = ok && ok83;

    // Scenario 82b/84: damaged aircraft retreat to the nearest air plant
    // instead of the land base center, and log the retreat.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit plant;
        plant.id = 8400; plant.def = 24; plant.x = 800.0f; plant.y = 50.0f; plant.z = 600.0f;
        plant.maxHealth = g.defs[24].health; plant.health = plant.maxHealth; plant.team = 1;
        g.units[plant.id] = plant;
        Unit plane;
        plane.id = 8410; plane.def = 26; plane.x = 2000.0f; plane.y = 50.0f; plane.z = 1400.0f;
        plane.maxHealth = 130.0f; plane.health = 20.0f; plane.team = 1;
        g.units[plane.id] = plane;
    }
    if (pinit(84, &cb) != 0) { std::printf("init84 failed\n"); return 1; }
    SInitEvent initEvent84{84, &cb, false};
    pevent(84, EVENT_INIT, &initEvent84);
    runFrames(84, 240);
    pevent(84, EVENT_RELEASE, &rel);
    prelease(84);
    bool airRetreatLog84 = g.logText.find("air retreat:") != std::string::npos;
    float airRetreatD84 = 1e9f;
    auto ft84 = g.fightTargets.find(8410);
    if (ft84 != g.fightTargets.end()) {
        airRetreatD84 = std::sqrt((ft84->second.first - 800.0f) * (ft84->second.first - 800.0f) +
                                  (ft84->second.second - 600.0f) * (ft84->second.second - 600.0f));
    }
    bool ok84 = g.badCommands == 0 && airRetreatLog84 && airRetreatD84 < 250.0f;
    std::printf("air-retreat scenario: logged=%d plantDist=%.0f bad=%d\n",
                int(airRetreatLog84), airRetreatD84, g.badCommands);
    ok = ok && ok84;

    // Scenario 85: critical ally resource sharing. Our own reserves are below
    // the old 72% overflow threshold but above the emergency floor; a
    // critically starved allied team still receives metal/energy and the share
    // is logged as critical.
    g = World{};
    setupDefs();
    g.mapW = 4000.0f; g.mapH = 3000.0f;
    g.metalIncome = 20.0f; g.energyIncome = 100.0f;
    g.metalCurrent = 600.0f; g.energyCurrent = 700.0f;
    g.teamCount = 2; g.myTeam = 1;
    g.allyTeamMetalCurrent = 50.0f; g.allyTeamEnergyCurrent = 50.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(85, &cb) != 0) { std::printf("init85 failed\n"); return 1; }
    SInitEvent initEvent85{85, &cb, false};
    pevent(85, EVENT_INIT, &initEvent85);
    runFrames(85, 1800);
    pevent(85, EVENT_RELEASE, &rel);
    prelease(85);
    bool critical85 = g.logText.find("critical") != std::string::npos &&
                      g.logText.find("resource share:") != std::string::npos;
    bool ok85 = g.badCommands == 0 && g.shareOrders >= 1 && critical85;
    std::printf("resource-share-critical scenario: shares=%d critical=%d bad=%d\n",
                g.shareOrders, int(critical85), g.badCommands);
    ok = ok && ok85;

    // Scenario 86: raid target safety pricing. Two visible enemy extractors
    // are available; the closer one is covered by a defensive tower cluster,
    // so the raider picks the farther unguarded extractor.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed86 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed86(8610, 6, 1500.0f, 900.0f, 1); // raider away from home guard
        for (int i = 0; i < 8; ++i)
            seed86(8620 + i, 18, 420.0f + (i % 4) * 35.0f, 420.0f + (i / 4) * 35.0f, 1);
        // Closer extractor A guarded by three light AA towers.
        seed86(8690, 2, 3600.0f, 2200.0f, 2);
        for (int i = 0; i < 3; ++i)
            seed86(8691 + i, 19, 3640.0f + i * 45.0f, 2250.0f, 2);
        // Farther unguarded extractor B.
        seed86(8699, 2, 4700.0f, 2600.0f, 2);
    }
    if (pinit(86, &cb) != 0) { std::printf("init86 failed\n"); return 1; }
    SInitEvent initEvent86{86, &cb, false};
    pevent(86, EVENT_INIT, &initEvent86);
    runFrames(86, 300);
    pevent(86, EVENT_RELEASE, &rel);
    prelease(86);
    bool raidLog86 = g.logText.find("raid target: chose") != std::string::npos;
    bool pickedB86 = false;
    auto ft86 = g.fightTargets.find(8610);
    if (ft86 != g.fightTargets.end()) {
        float dB = std::sqrt((ft86->second.first - 4700.0f) * (ft86->second.first - 4700.0f) +
                             (ft86->second.second - 2600.0f) * (ft86->second.second - 2600.0f));
        pickedB86 = dB < 350.0f;
    }
    bool ok86 = g.badCommands == 0 && raidLog86 && pickedB86;
    float rx86 = -1, rz86 = -1;
    if (ft86 != g.fightTargets.end()) { rx86 = ft86->second.first; rz86 = ft86->second.second; }
    std::printf("raid-safety scenario: logged=%d pickedSafe=%d target=(%.0f,%.0f) bad=%d\n",
                int(raidLog86), int(pickedB86), rx86, rz86, g.badCommands);
    ok = ok && ok86;

    // Scenario 87: air strike target independence. Air units must attack the
    // separately scored air target (here an enemy shield generator with a
    // strategic bonus) instead of the generic ground focus extractor.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed87 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed87(8701, 26, 700.0f, 500.0f, 1);
        seed87(8702, 26, 740.0f, 500.0f, 1);
        seed87(8703, 28, 700.0f, 560.0f, 1);
        seed87(8704, 28, 740.0f, 560.0f, 1);
        seed87(8710, 2, 1900.0f, 1300.0f, 2);   // closer generic focus extractor
        seed87(8711, 70, 2000.0f, 1300.0f, 2);  // air priority shield generator
    }
    if (pinit(87, &cb) != 0) { std::printf("init87 failed\n"); return 1; }
    SInitEvent initEvent87{87, &cb, false};
    pevent(87, EVENT_INIT, &initEvent87);
    runFrames(87, 600);
    pevent(87, EVENT_RELEASE, &rel);
    prelease(87);
    int hitsShield87 = 0, hitsMex87 = 0;
    auto hs87 = g.attackTargetCounts.find(8711);
    if (hs87 != g.attackTargetCounts.end()) hitsShield87 = hs87->second;
    auto hm87 = g.attackTargetCounts.find(8710);
    if (hm87 != g.attackTargetCounts.end()) hitsMex87 = hm87->second;
    bool airTargetLog87 = g.logText.find("air target:") != std::string::npos &&
                          g.logText.find("armguard") != std::string::npos;
    bool ok87 = g.badCommands == 0 && hitsShield87 >= 1 &&
                hitsShield87 > hitsMex87 && airTargetLog87;
    std::printf("air-target scenario: shieldHits=%d mexHits=%d logged=%d bad=%d\n",
                hitsShield87, hitsMex87, int(airTargetLog87), g.badCommands);
    ok = ok && ok87;

    // Scenario 88: coastal defense/AA. A water map base with a naval factory
    // and enemy aircraft nearby builds an AA tower covering the water point and
    // logs coastal defense placement.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.hasWater = true; g.waterStartX = 2000.0f;
    g.metalIncome = 260.0f; g.energyIncome = 1500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots = {500.0f, 50.0f, 500.0f, 700.0f, 50.0f, 550.0f,
               900.0f, 50.0f, 500.0f, 1050.0f, 50.0f, 600.0f};
    g.units[10] = {10, 1, 300.0f, 50.0f, 300.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid88 = 8800;
        auto seed88 = [&](int def, float x, float z, int team = 1) {
            Unit u; u.id = nid88++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[u.id] = u; else g.enemyUnits[u.id] = u;
        };
        seed88(3, 500.0f, 320.0f);
        seed88(13, 720.0f, 340.0f);
        for (int i = 0; i < 4; ++i)
            seed88(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 8; ++i)
            seed88(4, 850.0f + (i % 4) * 65.0f, 450.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 5; ++i)
            seed88(31, 1100.0f + (i % 3) * 65.0f, 450.0f + (i / 3) * 65.0f);
        for (int i = 0; i < 12; ++i)
            seed88(16, 1300.0f + (i % 4) * 50.0f, 700.0f + (i / 4) * 50.0f);
        for (int i = 0; i < 11; ++i)
            seed88(23, 1450.0f + (i % 4) * 65.0f, 1000.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 9; ++i)
            seed88(7, 700.0f + (i % 3) * 75.0f, 1050.0f + (i / 3) * 75.0f);
        seed88(12, 650.0f, 550.0f);
        seed88(30, 950.0f, 1250.0f);
        for (int i = 0; i < 4; ++i)
            seed88(39, 350.0f + i * 75.0f, 850.0f);
        for (int i = 0; i < 4; ++i)
            seed88(5, 350.0f + i * 60.0f, 1200.0f);
        seed88(40, 2300.0f, 1500.0f); // naval factory on water
        for (int i = 0; i < 3; ++i)
            seed88(26, 2400.0f + i * 55.0f, 1400.0f + (i % 2) * 55.0f, 2);
    }
    if (pinit(88, &cb) != 0) { std::printf("init88 failed\n"); return 1; }
    SInitEvent initEvent88{88, &cb, false};
    pevent(88, EVENT_INIT, &initEvent88);
    runFrames(88, 1800);
    pevent(88, EVENT_RELEASE, &rel);
    prelease(88);
    bool coastalLog88 = g.logText.find("coastal defense:") != std::string::npos &&
                        g.logText.find("(aa)") != std::string::npos;
    int coastalAA88 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def != 19 && kv.second.def != 62 && kv.second.def != 72) continue;
        if (kv.second.x > 1750.0f) coastalAA88++;
    }
    bool ok88 = g.badCommands == 0 && coastalLog88 && coastalAA88 >= 1;
    std::printf("coastal-defense scenario: aaNearWater=%d logged=%d bad=%d\n",
                coastalAA88, int(coastalLog88), g.badCommands);
    ok = ok && ok88;

    // Scenario 89: LRPC strategic target priority. A large but plain enemy
    // combat cluster must lose to a high-value strategic shield generator with
    // the new strategic target weighting, and the choice is logged.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 180.0f; g.energyIncome = 800.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed89 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed89(8900, 38, 500.0f, 300.0f, 1); // own LRPC battery
        for (int i = 0; i < 20; ++i)
            seed89(8940 + i, 18, 2200.0f + (i % 5) * 30.0f,
                   1600.0f + (i / 5) * 30.0f, 2);
        seed89(8990, 70, 3000.0f, 2000.0f, 2); // enemy shield generator
    }
    if (pinit(89, &cb) != 0) { std::printf("init89 failed\n"); return 1; }
    SInitEvent initEvent89{89, &cb, false};
    pevent(89, EVENT_INIT, &initEvent89);
    runFrames(89, 180);
    pevent(89, EVENT_RELEASE, &rel);
    prelease(89);
    bool pickedShield89 = false;
    auto at89 = g.attackAreaTargets.find(8900);
    if (at89 != g.attackAreaTargets.end()) {
        float d = std::sqrt((at89->second.first - 3000.0f) * (at89->second.first - 3000.0f) +
                            (at89->second.second - 2000.0f) * (at89->second.second - 2000.0f));
        pickedShield89 = d < 150.0f;
    }
    bool lrpcLog89 = g.logText.find("lrpc target:") != std::string::npos &&
                     g.logText.find("armguard") != std::string::npos;
    bool ok89 = g.badCommands == 0 && pickedShield89 && lrpcLog89;
    std::printf("lrpc-target scenario: pickedShield=%d logged=%d bad=%d\n",
                int(pickedShield89), int(lrpcLog89), g.badCommands);
    ok = ok && ok89;

    // Scenario 90: critical repair priority. A badly damaged shield generator
    // farther away must be chosen before a lightly damaged solar generator
    // closer to the constructor; critical repair preempts market projects and
    // logs the priority choice.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid90 = 9000;
        auto seed90 = [&](int def, float x, float z, float hpFrac = 1.0f) {
            Unit u; u.id = nid90++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health;
            u.health = u.maxHealth * hpFrac; u.team = 1;
            g.units[u.id] = u;
            return u.id;
        };
        seed90(3, 500.0f, 320.0f);
        seed90(13, 720.0f, 340.0f);
        for (int i = 0; i < 4; ++i)
            seed90(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 10; ++i)
            seed90(4, 950.0f + (i % 5) * 65.0f, 450.0f + (i / 5) * 65.0f);
        for (int i = 0; i < 5; ++i)
            seed90(31, 1250.0f + (i % 3) * 65.0f, 450.0f + (i / 3) * 65.0f);
        for (int i = 0; i < 12; ++i)
            seed90(16, 1450.0f + (i % 4) * 50.0f, 700.0f + (i / 4) * 50.0f);
        for (int i = 0; i < 11; ++i)
            seed90(23, 1650.0f + (i % 4) * 65.0f, 1000.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 9; ++i)
            seed90(7, 750.0f + (i % 3) * 75.0f, 1050.0f + (i / 3) * 75.0f);
        seed90(12, 550.0f, 550.0f);
        seed90(30, 950.0f, 1250.0f);
        for (int i = 0; i < 4; ++i)
            seed90(39, 300.0f + i * 75.0f, 850.0f);
        Unit ctor = {9001, 5, 1000.0f, 50.0f, 800.0f, false, -1, 100.0f, 100.0f, 1};
        g.units[ctor.id] = ctor;
        seed90(4, 930.0f, 760.0f, 0.50f);   // closer lightly damaged solar
        int shieldId = seed90(70, 1500.0f, 1100.0f, 0.10f); // distant critical shield
        (void)shieldId;
    }
    if (pinit(90, &cb) != 0) { std::printf("init90 failed\n"); return 1; }
    SInitEvent initEvent90{90, &cb, false};
    pevent(90, EVENT_INIT, &initEvent90);
    runFrames(90, 120);
    pevent(90, EVENT_RELEASE, &rel);
    prelease(90);
    int repaired90 = 0, shieldTargets90 = 0;
    for (auto& kv : g.repairTargets) {
        auto tit = g.units.find(kv.second);
        if (tit == g.units.end()) continue;
        repaired90++;
        if (tit->second.def == 70) shieldTargets90++;
    }
    bool priorityLog90 = g.logText.find("repair priority:") != std::string::npos;
    bool ok90 = g.badCommands == 0 && repaired90 >= 1 && shieldTargets90 >= 1 &&
                priorityLog90;
    std::printf("repair-priority scenario: repairs=%d shield=%d logged=%d bad=%d\n",
                repaired90, shieldTargets90, int(priorityLog90), g.badCommands);
    ok = ok && ok90;

    // Scenario 91: strategic projects defer under a ground threat near home.
    // With prerequisites and income satisfied, gantry/fusion/LRPC/nuke would
    // otherwise start, but a ground enemy force near the base defers them.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 260.0f; g.energyIncome = 1500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid91 = 9100;
        auto seed91 = [&](int def, float x, float z, int team = 1) {
            Unit u; u.id = nid91++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[u.id] = u; else g.enemyUnits[u.id] = u;
        };
        seed91(3, 450.0f, 300.0f);
        seed91(13, 700.0f, 320.0f);
        for (int i = 0; i < 4; ++i)
            seed91(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 8; ++i)
            seed91(4, 1100.0f + (i % 4) * 70.0f, 450.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 5; ++i)
            seed91(31, 1350.0f + (i % 3) * 70.0f, 500.0f + (i / 3) * 70.0f);
        for (int i = 0; i < 12; ++i)
            seed91(16, 1550.0f + (i % 4) * 55.0f, 700.0f + (i / 4) * 55.0f);
        for (int i = 0; i < 11; ++i)
            seed91(23, 1750.0f + (i % 4) * 70.0f, 1000.0f + (i / 4) * 70.0f);
        for (int i = 0; i < 9; ++i)
            seed91(7, 750.0f + (i % 3) * 80.0f, 1050.0f + (i / 3) * 80.0f);
        seed91(12, 550.0f, 500.0f);
        seed91(30, 900.0f, 1300.0f);
        seed91(30, 1040.0f, 1300.0f);
        for (int i = 0; i < 4; ++i)
            seed91(39, 300.0f + i * 80.0f, 800.0f);
        for (int i = 0; i < 4; ++i)
            seed91(5, 300.0f + i * 60.0f, 1150.0f);
        for (int i = 0; i < 6; ++i)
            seed91(18, 700.0f + (i % 3) * 45.0f, 700.0f + (i / 3) * 45.0f, 2);
    }
    if (pinit(91, &cb) != 0) { std::printf("init91 failed\n"); return 1; }
    SInitEvent initEvent91{91, &cb, false};
    pevent(91, EVENT_INIT, &initEvent91);
    runFrames(91, 1200);
    pevent(91, EVENT_RELEASE, &rel);
    prelease(91);
    int ordGantry91 = g.buildOrdersByDef[21];
    int ordFusion91 = g.buildOrdersByDef[30];
    int ordNuke91 = g.buildOrdersByDef[37];
    int ordLrpc91 = g.buildOrdersByDef[38];
    bool deferLog91 = g.logText.find("strategic defer:") != std::string::npos;
    bool ok91 = g.badCommands == 0 && ordGantry91 == 0 && ordFusion91 == 0 &&
                ordNuke91 == 0 && ordLrpc91 == 0 && deferLog91;
    std::printf("strategic-defer scenario: gantry=%d fusion=%d nuke=%d lrpc=%d logged=%d bad=%d\n",
                ordGantry91, ordFusion91, ordNuke91, ordLrpc91,
                int(deferLog91), g.badCommands);
    ok = ok && ok91;

    // Scenario 92: fighter intercept prioritization. Enemy bombers must be
    // prioritized over a closer enemy fighter when both threaten own airspace.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed92 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed92(9200, 26, 900.0f, 600.0f, 1);
        seed92(9201, 26, 940.0f, 620.0f, 1);
        seed92(9290, 26, 1500.0f, 1000.0f, 2); // closer enemy fighter
        seed92(9291, 28, 2300.0f, 1500.0f, 2); // farther enemy bomber
    }
    if (pinit(92, &cb) != 0) { std::printf("init92 failed\n"); return 1; }
    SInitEvent initEvent92{92, &cb, false};
    pevent(92, EVENT_INIT, &initEvent92);
    runFrames(92, 180);
    pevent(92, EVENT_RELEASE, &rel);
    prelease(92);
    int hitBomber92 = 0, hitFighter92 = 0;
    auto hb92 = g.attackTargetCounts.find(9291);
    if (hb92 != g.attackTargetCounts.end()) hitBomber92 = hb92->second;
    auto hf92 = g.attackTargetCounts.find(9290);
    if (hf92 != g.attackTargetCounts.end()) hitFighter92 = hf92->second;
    bool ok92 = g.badCommands == 0 && hitBomber92 >= 1 &&
                hitBomber92 > hitFighter92 &&
                g.logText.find("air intercept:") != std::string::npos;
    std::printf("air-intercept-priority scenario: bomberHits=%d fighterHits=%d bad=%d\n",
                hitBomber92, hitFighter92, g.badCommands);
    ok = ok && ok92;

    // Scenario 93: mass enemy air triggers the early 3:00 T2 emergency gate
    // just like visible enemy heavy tech.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    for (int i = 0; i < 4; ++i) {
        Unit air;
        air.id = 9300 + i; air.def = 26;
        air.x = 4000.0f + i * 40.0f; air.y = 50.0f; air.z = 3200.0f + (i % 2) * 40.0f;
        air.maxHealth = g.defs[26].health; air.health = air.maxHealth; air.team = 2;
        g.enemyUnits[air.id] = air;
    }
    if (pinit(93, &cb) != 0) { std::printf("init93 failed\n"); return 1; }
    SInitEvent initEvent93{93, &cb, false};
    pevent(93, EVENT_INIT, &initEvent93);
    runFrames(93, 7200);
    pevent(93, EVENT_RELEASE, &rel);
    prelease(93);
    bool ordered180_93 = g.logText.find("t2 plan: lab ordered at 180.0s") != std::string::npos;
    bool ok93 = g.badCommands == 0 && ordered180_93;
    std::printf("air-tech-urgency scenario: ordered180=%d bad=%d\n",
                int(ordered180_93), g.badCommands);
    ok = ok && ok93;

    // Scenario 94: nano tower repairs damaged critical buildings in range
    // when it has no unfinished construction to assist.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit nano;
        nano.id = 9400; nano.def = 16; nano.x = 700.0f; nano.y = 50.0f; nano.z = 500.0f;
        nano.maxHealth = g.defs[16].health; nano.health = nano.maxHealth; nano.team = 1;
        g.units[nano.id] = nano;
        Unit shieldUnit;
        shieldUnit.id = 9410; shieldUnit.def = 70; shieldUnit.x = 820.0f; shieldUnit.y = 50.0f;
        shieldUnit.z = 560.0f;
        shieldUnit.maxHealth = 2500.0f; shieldUnit.health = 700.0f; shieldUnit.team = 1;
        g.units[shieldUnit.id] = shieldUnit;
    }
    if (pinit(94, &cb) != 0) { std::printf("init94 failed\n"); return 1; }
    SInitEvent initEvent94{94, &cb, false};
    pevent(94, EVENT_INIT, &initEvent94);
    runFrames(94, 120);
    pevent(94, EVENT_RELEASE, &rel);
    prelease(94);
    bool repairedShield94 = false;
    auto rt94 = g.repairTargets.find(9400);
    if (rt94 != g.repairTargets.end() && rt94->second == 9410) repairedShield94 = true;
    bool nanoLog94 = g.logText.find("nano repair:") != std::string::npos;
    bool ok94 = g.badCommands == 0 && repairedShield94 && nanoLog94;
    std::printf("nano-repair scenario: targetShield=%d logged=%d bad=%d\n",
                int(repairedShield94), int(nanoLog94), g.badCommands);
    ok = ok && ok94;

    // Scenario 95: forward field reclaim. A constructor standing far from home
    // near reclaimable features clears them before taking another market job.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.features.clear();
    g.features[950] = {950, 1, 3700.0f, 2550.0f, true, 80.0f, 1.0f, -1};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid95 = 9500;
        auto seed95 = [&](int def, float x, float z, int team = 1) {
            Unit u; u.id = nid95++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[u.id] = u; else g.enemyUnits[u.id] = u;
        };
        seed95(3, 500.0f, 320.0f);
        seed95(13, 720.0f, 340.0f);
        for (int i = 0; i < 4; ++i)
            seed95(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 8; ++i)
            seed95(4, 950.0f + (i % 4) * 65.0f, 450.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 5; ++i)
            seed95(31, 1250.0f + (i % 3) * 65.0f, 450.0f + (i / 3) * 65.0f);
        for (int i = 0; i < 12; ++i)
            seed95(16, 1450.0f + (i % 4) * 50.0f, 700.0f + (i / 4) * 50.0f);
        for (int i = 0; i < 11; ++i)
            seed95(23, 1650.0f + (i % 4) * 65.0f, 1000.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 9; ++i)
            seed95(7, 750.0f + (i % 3) * 75.0f, 1050.0f + (i / 3) * 75.0f);
        seed95(12, 550.0f, 500.0f);
        seed95(19, 550.0f, 600.0f);
        seed95(19, 630.0f, 600.0f);
        seed95(30, 900.0f, 1300.0f);
        for (int i = 0; i < 4; ++i)
            seed95(39, 300.0f + i * 75.0f, 850.0f);
        Unit farCtor = {9590, 5, 3500.0f, 50.0f, 2450.0f, false, -1, 100.0f, 100.0f, 1};
        g.units[farCtor.id] = farCtor;
    }
    if (pinit(95, &cb) != 0) { std::printf("init95 failed\n"); return 1; }
    SInitEvent initEvent95{95, &cb, false};
    pevent(95, EVENT_INIT, &initEvent95);
    runFrames(95, 120);
    pevent(95, EVENT_RELEASE, &rel);
    prelease(95);
    bool fieldLog95 = g.logText.find("field reclaim:") != std::string::npos;
    bool ok95 = g.badCommands == 0 && fieldLog95 && g.reclaimOrders >= 1;
    std::printf("field-reclaim scenario: reclaim=%d logged=%d bad=%d\n",
                g.reclaimOrders, int(fieldLog95), g.badCommands);
    ok = ok && ok95;

    // Scenario 96: resurrection value priority. A resurrection bot chooses a
    // farther valuable heavy-unit wreck over a closer cheap raider wreck.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit rez;
        rez.id = 9600; rez.def = 43; rez.x = 1000.0f; rez.y = 50.0f; rez.z = 800.0f;
        rez.maxHealth = g.defs[43].health; rez.health = rez.maxHealth; rez.team = 1;
        g.units[rez.id] = rez;
        g.features[9610] = {9610, 2, 1050.0f, 820.0f, false, 0.0f, 1.0f, 6}; // cheap wreck near
        g.features[9611] = {9611, 3, 1300.0f, 1000.0f, false, 0.0f, 1.0f, 22}; // heavy wreck farther
    }
    if (pinit(96, &cb) != 0) { std::printf("init96 failed\n"); return 1; }
    SInitEvent initEvent96{96, &cb, false};
    pevent(96, EVENT_INIT, &initEvent96);
    runFrames(96, 90);
    pevent(96, EVENT_RELEASE, &rel);
    prelease(96);
    bool pickedHeavy96 = false;
    if (!g.resurrectTargets.empty()) {
        auto t = g.resurrectTargets.front();
        float d = std::sqrt((t.first - 1300.0f) * (t.first - 1300.0f) +
                            (t.second - 1000.0f) * (t.second - 1000.0f));
        pickedHeavy96 = d < 100.0f;
    }
    bool rezLog96 = g.logText.find("resurrect priority:") != std::string::npos &&
                    g.logText.find("armmar") != std::string::npos;
    bool ok96 = g.badCommands == 0 && pickedHeavy96 && rezLog96;
    std::printf("resurrect-priority scenario: pickedHeavy=%d logged=%d bad=%d\n",
                int(pickedHeavy96), int(rezLog96), g.badCommands);
    ok = ok && ok96;

    // Scenario 97: multi-factory queued-role balancing. Once scripted opening
    // rhythms are exhausted, several factories must see each other's queued
    // combat roles instead of all duplicating the same missing role.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 300.0f; g.energyIncome = 4000.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed97 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed97(9700 + i, 3, 500.0f + i * 260.0f, 320.0f + (i % 2) * 100.0f);
        seed97(9710, 12, 550.0f, 650.0f);
        seed97(9711, 16, 700.0f, 650.0f);
        seed97(9712, 2, 300.0f, 600.0f);
        seed97(9713, 4, 300.0f, 750.0f);
        seed97(9714, 5, 420.0f, 700.0f);
        seed97(9715, 5, 460.0f, 700.0f);
    }
    if (pinit(97, &cb) != 0) { std::printf("init97 failed\n"); return 1; }
    SInitEvent initEvent97{97, &cb, false};
    pevent(97, EVENT_INIT, &initEvent97);
    runFrames(97, 2400);
    pevent(97, EVENT_RELEASE, &rel);
    prelease(97);
    std::map<int, int> roleQ97;
    int queued97 = 0;
    for (auto& q : g.factoryQueue) {
        auto dit = g.defs.find(q.second);
        if (dit == g.defs.end() || dit->second.builder) continue;
        int r = int(dit->second.attack ? 1 : 0);
        (void)r;
        queued97++;
    }
    // Count how many factories hold at least one combat slot and distinct defs.
    std::set<int> defs97;
    for (auto& q : g.factoryQueue) {
        auto dit = g.defs.find(q.second);
        if (dit == g.defs.end() || dit->second.builder) continue;
        defs97.insert(q.second);
    }
    bool ok97 = g.badCommands == 0 && queued97 >= 2 && defs97.size() >= 2;
    std::printf("queued-role-balance scenario: queued=%d distinctDefs=%zu bad=%d\n",
                queued97, defs97.size(), g.badCommands);
    ok = ok && ok97;

    // Scenario 98: air strike hold returns aircraft to the nearest air plant
    // (not just the land base center) when an air plant exists.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed98 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed98(9800, 3, 450.0f, 320.0f, 1);
        seed98(9801, 24, 950.0f, 650.0f, 1); // air plant
        for (int i = 0; i < 4; ++i)
            seed98(9810 + i, 18, 420.0f + i * 35.0f, 430.0f, 1);
        seed98(9820, 28, 1600.0f, 1200.0f, 1);
        seed98(9821, 28, 1650.0f, 1220.0f, 1);
        seed98(9830, 19, 3400.0f, 3000.0f, 2);
        seed98(9831, 19, 3520.0f, 3000.0f, 2);
        seed98(9832, 19, 3460.0f, 3120.0f, 2);
    }
    if (pinit(98, &cb) != 0) { std::printf("init98 failed\n"); return 1; }
    SInitEvent initEvent98{98, &cb, false};
    pevent(98, EVENT_INIT, &initEvent98);
    runFrames(98, 900);
    pevent(98, EVENT_RELEASE, &rel);
    prelease(98);
    bool held98 = g.logText.find("air strike held") != std::string::npos;
    bool movedToPlant98 = false;
    for (int pid : {9820, 9821}) {
        auto mt = g.moveTargets.find(pid);
        if (mt == g.moveTargets.end()) continue;
        float d = std::sqrt((mt->second.first - 950.0f) * (mt->second.first - 950.0f) +
                            (mt->second.second - 650.0f) * (mt->second.second - 650.0f));
        if (d < 300.0f) movedToPlant98 = true;
    }
    bool ok98 = g.badCommands == 0 && held98 && movedToPlant98 && g.moveOrders >= 1;
    std::printf("air-hold-retreat scenario: held=%d toPlant=%d moves=%d bad=%d\n",
                int(held98), int(movedToPlant98), g.moveOrders, g.badCommands);
    ok = ok && ok98;

    // Scenario 99: T1 fodder bias once T2 land production stands. Late T1 lab
    // orders should favor cheap raider bodies over heavier assault units.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 300.0f; g.energyIncome = 4000.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid99 = 9900;
        auto seed99 = [&](int def, float x, float z) {
            Unit u; u.id = nid99++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
            return u.id;
        };
        for (int i = 0; i < 4; ++i)
            seed99(3, 500.0f + i * 260.0f, 320.0f + (i % 2) * 100.0f);
        seed99(13, 700.0f, 600.0f);
        for (int i = 0; i < 4; ++i)
            seed99(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 10; ++i)
            seed99(4, 1100.0f + (i % 5) * 65.0f, 460.0f + (i / 5) * 65.0f);
        for (int i = 0; i < 5; ++i)
            seed99(31, 1450.0f + (i % 3) * 65.0f, 500.0f + (i / 3) * 65.0f);
        for (int i = 0; i < 12; ++i)
            seed99(16, 1650.0f + (i % 4) * 50.0f, 750.0f + (i / 4) * 50.0f);
        for (int i = 0; i < 11; ++i)
            seed99(23, 1850.0f + (i % 4) * 65.0f, 1050.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 9; ++i)
            seed99(7, 850.0f + (i % 3) * 75.0f, 1150.0f + (i / 3) * 75.0f);
        seed99(12, 650.0f, 650.0f);
        seed99(5, 420.0f, 700.0f);
        seed99(5, 460.0f, 700.0f);
    }
    if (pinit(99, &cb) != 0) { std::printf("init99 failed\n"); return 1; }
    SInitEvent initEvent99{99, &cb, false};
    pevent(99, EVENT_INIT, &initEvent99);
    runFrames(99, 2400);
    pevent(99, EVENT_RELEASE, &rel);
    prelease(99);
    int cheapRaiders99 = 0, otherCombat99 = 0;
    for (auto& kv : g.factoryOrdersByFactory) {
        auto fit = g.units.find(kv.first);
        if (fit == g.units.end() || fit->second.def != 3) continue;
        for (const auto& of : kv.second) {
            if (of.second < 1200) continue;
            auto dit = g.defs.find(of.first);
            if (dit == g.defs.end() || dit->second.builder) continue;
            if (dit->second.metal <= 80.0f) cheapRaiders99++;
            else otherCombat99++;
        }
    }
    bool ok99 = g.badCommands == 0 && cheapRaiders99 >= 4 &&
                cheapRaiders99 > otherCombat99;
    std::printf("t1-fodder-bias scenario: cheap=%d other=%d bad=%d\n",
                cheapRaiders99, otherCombat99, g.badCommands);
    ok = ok && ok99;

    // Scenario 100: energy-stalled production favors low-energy units.
    // Armrock gets a large energy cost while armpw stays free; under a power
    // stall late T1 lab production must prefer the cheap-energy unit.
    g = World{};
    setupDefs();
    g.defs[18].energy = 800.0f;
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 300.0f; g.energyIncome = 2.0f; g.energyCurrent = 40.0f;
    g.metalCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid100 = 10000;
        auto seed100 = [&](int def, float x, float z) {
            Unit u; u.id = nid100++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
            return u.id;
        };
        for (int i = 0; i < 4; ++i)
            seed100(3, 500.0f + i * 260.0f, 320.0f + (i % 2) * 100.0f);
        seed100(13, 700.0f, 600.0f);
        for (int i = 0; i < 4; ++i)
            seed100(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 10; ++i)
            seed100(4, 1100.0f + (i % 5) * 65.0f, 460.0f + (i / 5) * 65.0f);
        for (int i = 0; i < 5; ++i)
            seed100(31, 1450.0f + (i % 3) * 65.0f, 500.0f + (i / 3) * 65.0f);
        for (int i = 0; i < 12; ++i)
            seed100(16, 1650.0f + (i % 4) * 50.0f, 750.0f + (i / 4) * 50.0f);
        for (int i = 0; i < 11; ++i)
            seed100(23, 1850.0f + (i % 4) * 65.0f, 1050.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 9; ++i)
            seed100(7, 850.0f + (i % 3) * 75.0f, 1150.0f + (i / 3) * 75.0f);
        seed100(12, 650.0f, 650.0f);
        seed100(5, 420.0f, 700.0f);
        seed100(5, 460.0f, 700.0f);
    }
    if (pinit(100, &cb) != 0) { std::printf("init100 failed\n"); return 1; }
    SInitEvent initEvent100{100, &cb, false};
    pevent(100, EVENT_INIT, &initEvent100);
    runFrames(100, 2400);
    pevent(100, EVENT_RELEASE, &rel);
    prelease(100);
    int lowEnergy100 = 0, highEnergy100 = 0;
    for (auto& kv : g.factoryOrdersByFactory) {
        auto fit = g.units.find(kv.first);
        if (fit == g.units.end() || fit->second.def != 3) continue;
        for (const auto& of : kv.second) {
            if (of.second < 1200) continue;
            auto dit = g.defs.find(of.first);
            if (dit == g.defs.end() || dit->second.builder) continue;
            if (dit->second.energy > 300.0f) highEnergy100++;
            else lowEnergy100++;
        }
    }
    bool ok100 = g.badCommands == 0 && lowEnergy100 >= 4 &&
                 lowEnergy100 > highEnergy100;
    std::printf("energy-stall-production scenario: lowE=%d highE=%d bad=%d\n",
                lowEnergy100, highEnergy100, g.badCommands);
    ok = ok && ok100;

    // Scenario 101: ground focus prioritizes strategic structures. A squad
    // must focus an enemy shield generator slightly farther than an enemy
    // assault unit instead of only the nearest armed defender.
    g = World{};
    setupDefs();
    g.mapW = 10000.0f; g.mapH = 8000.0f;
    g.metalIncome = 120.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed101 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed101(10100 + i, 18, 5280.0f + (i % 2) * 35.0f,
                    4180.0f + (i / 2) * 35.0f, 1);
        seed101(10190, 18, 6000.0f, 4500.0f, 2); // armed assault
        seed101(10191, 70, 6060.0f, 4500.0f, 2); // slightly farther shield
    }
    if (pinit(101, &cb) != 0) { std::printf("init101 failed\n"); return 1; }
    SInitEvent initEvent101{101, &cb, false};
    pevent(101, EVENT_INIT, &initEvent101);
    runFrames(101, 180);
    pevent(101, EVENT_RELEASE, &rel);
    prelease(101);
    int hitShield101 = 0, hitAssault101 = 0;
    auto hs101 = g.attackTargetCounts.find(10191);
    if (hs101 != g.attackTargetCounts.end()) hitShield101 = hs101->second;
    auto ha101 = g.attackTargetCounts.find(10190);
    if (ha101 != g.attackTargetCounts.end()) hitAssault101 = ha101->second;
    bool ok101 = g.badCommands == 0 && hitShield101 >= 1 &&
                 hitShield101 > hitAssault101;
    std::printf("ground-focus-strategic scenario: shieldHits=%d assaultHits=%d bad=%d\n",
                hitShield101, hitAssault101, g.badCommands);
    ok = ok && ok101;

    // Scenario 102: remembered-structure safety pricing. Two enemy extractors
    // are seen, the nearer one covered by a strong enemy cluster; after they
    // vanish, scouting should prefer the farther but safer remembered target.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit scout;
        scout.id = 10210; scout.def = 18; scout.x = 400.0f; scout.y = 50.0f; scout.z = 400.0f;
        scout.maxHealth = g.defs[18].health; scout.health = scout.maxHealth; scout.team = 1;
        g.units[scout.id] = scout;
    }
    if (pinit(102, &cb) != 0) { std::printf("init102 failed\n"); return 1; }
    SInitEvent initEvent102{102, &cb, false};
    pevent(102, EVENT_INIT, &initEvent102);
    for (int f102 = 0; f102 <= 600; ++f102) {
        g.frame = f102;
        advanceWorld();
        if (f102 == 0) {
            Unit mexNear;
            mexNear.id = 10290; mexNear.def = 2; mexNear.x = 2200.0f; mexNear.z = 1300.0f;
            mexNear.maxHealth = 100.0f; mexNear.health = 100.0f; mexNear.team = 2;
            g.enemyUnits[mexNear.id] = mexNear;
            Unit mexFar;
            mexFar.id = 10291; mexFar.def = 2; mexFar.x = 3000.0f; mexFar.z = 2000.0f;
            mexFar.maxHealth = 100.0f; mexFar.health = 100.0f; mexFar.team = 2;
            g.enemyUnits[mexFar.id] = mexFar;
            for (int i = 0; i < 4; ++i) {
                Unit guard;
                guard.id = 10280 + i; guard.def = 18;
                guard.x = 2240.0f + (i % 2) * 30.0f;
                guard.z = 1330.0f + (i / 2) * 30.0f;
                guard.maxHealth = g.defs[18].health; guard.health = guard.maxHealth;
                guard.team = 2;
                g.enemyUnits[guard.id] = guard;
            }
        }
        if (f102 == 181) g.enemyUnits.clear();
        SUpdateEvent ev{f102};
        pevent(102, EVENT_UPDATE, &ev);
    }
    pevent(102, EVENT_RELEASE, &rel);
    prelease(102);
    bool scoutSafe102 = g.logText.find("scout target: remembered") != std::string::npos &&
                        g.logText.find("at (3000,2000)") != std::string::npos;
    bool ok102 = g.badCommands == 0 && scoutSafe102;
    std::printf("memory-safety scenario: pickedSafe=%d bad=%d\n",
                int(scoutSafe102), g.badCommands);
    ok = ok && ok102;

    // Scenario 103: anti-nuke stockpile scales with visible enemy nuke silos.
    // Two enemy silos raise the reserve target to 14 rounds (stockpile queue
    // steps of 5 -> 15 stocked), and the reserve choice is logged.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit anti;
        anti.id = 10300; anti.def = 36; anti.x = 500.0f; anti.y = 50.0f; anti.z = 320.0f;
        anti.maxHealth = g.defs[36].health; anti.health = anti.maxHealth; anti.team = 1;
        anti.stockpile = 0;
        g.units[anti.id] = anti;
        for (int i = 0; i < 2; ++i) {
            Unit silo;
            silo.id = 10390 + i; silo.def = 37;
            silo.x = 3500.0f + i * 120.0f; silo.y = 50.0f; silo.z = 2500.0f;
            silo.maxHealth = g.defs[37].health; silo.health = silo.maxHealth; silo.team = 2;
            g.enemyUnits[silo.id] = silo;
        }
    }
    if (pinit(103, &cb) != 0) { std::printf("init103 failed\n"); return 1; }
    SInitEvent initEvent103{103, &cb, false};
    pevent(103, EVENT_INIT, &initEvent103);
    runFrames(103, 180);
    pevent(103, EVENT_RELEASE, &rel);
    prelease(103);
    int antiStock103 = 0;
    auto ait103 = g.units.find(10300);
    if (ait103 != g.units.end()) antiStock103 = ait103->second.stockpile;
    bool reserveLog103 = g.logText.find("antinuke reserve:") != std::string::npos;
    bool ok103 = g.badCommands == 0 && antiStock103 >= 14 && reserveLog103;
    std::printf("antinuke-stockpile scenario: stock=%d logged=%d bad=%d\n",
                antiStock103, int(reserveLog103), g.badCommands);
    ok = ok && ok103;

    // Scenario 104: naval fleet cap is independent of the land army value.
    // A huge land army saturates the land cap, but the shipyard must still
    // build ships up to the naval fleet target and log the naval budget.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.hasWater = true; g.waterStartX = 1400.0f;
    g.metalIncome = 60.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit yard;
        yard.id = 10400; yard.def = 40; yard.x = 1500.0f; yard.y = -50.0f; yard.z = 1500.0f;
        yard.maxHealth = g.defs[40].health; yard.health = yard.maxHealth; yard.team = 1;
        g.units[yard.id] = yard;
        for (int i = 0; i < 60; ++i) {
            Unit land;
            land.id = 10410 + i; land.def = 18;
            land.x = 300.0f + (i % 10) * 40.0f; land.z = 400.0f + (i / 10) * 40.0f;
            land.maxHealth = g.defs[18].health; land.health = land.maxHealth; land.team = 1;
            g.units[land.id] = land;
        }
    }
    if (pinit(104, &cb) != 0) { std::printf("init104 failed\n"); return 1; }
    SInitEvent initEvent104{104, &cb, false};
    pevent(104, EVENT_INIT, &initEvent104);
    runFrames(104, 1200);
    pevent(104, EVENT_RELEASE, &rel);
    prelease(104);
    int ships104 = 0;
    for (auto& kv : g.units)
        if (kv.second.def == 41 || kv.second.def == 42) ships104++;
    bool navLog104 = g.logText.find("naval build:") != std::string::npos;
    bool ok104 = g.badCommands == 0 && ships104 >= 1 && navLog104;
    std::printf("naval-fleet-cap scenario: ships=%d logged=%d bad=%d\n",
                ships104, int(navLog104), g.badCommands);
    ok = ok && ok104;

    // Scenario 105: independent air wing budget. A saturated land army must
    // not stop the air plant from producing combat aircraft up to its wing cap.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit airPlant;
        airPlant.id = 10500; airPlant.def = 24; airPlant.x = 800.0f; airPlant.y = 50.0f;
        airPlant.z = 600.0f;
        airPlant.maxHealth = g.defs[24].health; airPlant.health = airPlant.maxHealth;
        airPlant.team = 1;
        g.units[airPlant.id] = airPlant;
        for (int i = 0; i < 60; ++i) {
            Unit land;
            land.id = 10510 + i; land.def = 18;
            land.x = 300.0f + (i % 10) * 40.0f; land.z = 400.0f + (i / 10) * 40.0f;
            land.maxHealth = g.defs[18].health; land.health = land.maxHealth; land.team = 1;
            g.units[land.id] = land;
        }
    }
    if (pinit(105, &cb) != 0) { std::printf("init105 failed\n"); return 1; }
    SInitEvent initEvent105{105, &cb, false};
    pevent(105, EVENT_INIT, &initEvent105);
    runFrames(105, 1400);
    pevent(105, EVENT_RELEASE, &rel);
    prelease(105);
    int aircraft105 = 0;
    for (auto& kv : g.units) {
        if (kv.second.def != 26 && kv.second.def != 27 && kv.second.def != 28) continue;
        if (kv.second.team != 1) continue;
        aircraft105++;
    }
    bool airLog105 = g.logText.find("air build:") != std::string::npos;
    bool ok105 = g.badCommands == 0 && aircraft105 >= 5 && airLog105;
    std::printf("air-wing-cap scenario: aircraft=%d logged=%d bad=%d\n",
                aircraft105, int(airLog105), g.badCommands);
    ok = ok && ok105;

    // Scenario 106: obsolete reclaim waits for five fusion reactors. With
    // four fusion reactors, excess basic solar/converters must not be
    // reclaimed and logged; the earlier premature reclaim loop is prevented.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 20.0f; g.energyIncome = 80.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.features.clear();
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid106 = 10600;
        auto seed106 = [&](int def, float x, float z) {
            Unit u; u.id = nid106++; u.def = def; u.x = x; u.z = z;
            u.health = g.defs[def].health; u.maxHealth = u.health; u.team = 1;
            g.units[u.id] = u;
        };
        seed106(3, 500.0f, 300.0f);
        for (int i = 0; i < 8; ++i)
            seed106(31, 1000.0f + i * 40.0f, 700.0f);
        for (int i = 0; i < 4; ++i)
            seed106(32, 1300.0f + i * 90.0f, 700.0f);
        for (int i = 0; i < 4; ++i)
            seed106(30, 900.0f + i * 120.0f, 1250.0f);
        for (int i = 0; i < 10; ++i)
            seed106(4, 650.0f + i * 70.0f, 380.0f);
        seed106(16, 800.0f, 420.0f);
        seed106(5, 350.0f, 550.0f);
        seed106(5, 400.0f, 550.0f);
    }
    if (pinit(106, &cb) != 0) { std::printf("init106 failed\n"); return 1; }
    SInitEvent initEvent106{106, &cb, false};
    pevent(106, EVENT_INIT, &initEvent106);
    runFrames(106, 240);
    pevent(106, EVENT_RELEASE, &rel);
    prelease(106);
    bool obsoleteLog106 = g.logText.find("obsolete reclaim:") != std::string::npos;
    bool ok106 = g.badCommands == 0 && g.reclaimOrders == 0 && !obsoleteLog106;
    std::printf("reclaim-gate scenario: reclaim=%d logged=%d bad=%d\n",
                g.reclaimOrders, int(obsoleteLog106), g.badCommands);
    ok = ok && ok106;

    // Scenario 107: T2 constructor detection when its only T2 build option is
    // the advanced extractor (as BAR's corack does). It must be recognized as
    // a real constructor and produced by the advanced lab.
    g = World{};
    setupDefs();
    g.defs[74] = {"armack", 430, 0, 33.0f, true, true, 0, 0, 0, 0, 0, 0, {29}};
    g.defs[74].health = 1000.0f; g.defs[74].buildSpeed = 10.0f;
    g.defs[13].builds = {74, 18};
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 300.0f; g.energyIncome = 2000.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 300.0f, 50.0f, 300.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit lab;
        lab.id = 10700; lab.def = 13; lab.x = 600.0f; lab.y = 50.0f; lab.z = 350.0f;
        lab.maxHealth = g.defs[13].health; lab.health = lab.maxHealth; lab.team = 1;
        g.units[lab.id] = lab;
    }
    if (pinit(107, &cb) != 0) { std::printf("init107 failed\n"); return 1; }
    SInitEvent initEvent107{107, &cb, false};
    pevent(107, EVENT_INIT, &initEvent107);
    runFrames(107, 1200);
    pevent(107, EVENT_RELEASE, &rel);
    prelease(107);
    bool orderedT2Ctor107 = false;
    auto fo107 = g.factoryOrdersByFactory.find(10700);
    if (fo107 != g.factoryOrdersByFactory.end()) {
        for (const auto& of : fo107->second)
            if (of.first == 74) orderedT2Ctor107 = true;
    }
    bool ok107 = g.badCommands == 0 && orderedT2Ctor107;
    std::printf("t2-constructor-detect scenario: orderedCorack=%d bad=%d\n",
                int(orderedT2Ctor107), g.badCommands);
    ok = ok && ok107;

    // Scenario 108: builder retreat releases its pending far-mex site instead
    // of locking the constructor until timeout and blacklisting the spot.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 600.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots = {300.0f, 50.0f, 300.0f, 450.0f, 50.0f, 350.0f,
               620.0f, 50.0f, 420.0f, 850.0f, 50.0f, 500.0f,
               4700.0f, 50.0f, 3000.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid108 = 10800;
        auto seed108 = [&](int def, float x, float z, int team = 1) {
            Unit u; u.id = nid108++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[u.id] = u; else g.enemyUnits[u.id] = u;
            return u.id;
        };
        seed108(3, 450.0f, 300.0f);
        seed108(13, 700.0f, 320.0f);
        for (int i = 0; i < 4; ++i)
            seed108(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        for (int i = 0; i < 10; ++i)
            seed108(4, 950.0f + (i % 5) * 60.0f, 450.0f + (i / 5) * 60.0f);
        for (int i = 0; i < 5; ++i)
            seed108(31, 1250.0f + (i % 3) * 60.0f, 450.0f + (i / 3) * 60.0f);
        for (int i = 0; i < 12; ++i)
            seed108(16, 1450.0f + (i % 4) * 50.0f, 700.0f + (i / 4) * 50.0f);
        for (int i = 0; i < 11; ++i)
            seed108(23, 1650.0f + (i % 4) * 65.0f, 1000.0f + (i / 4) * 65.0f);
        for (int i = 0; i < 9; ++i)
            seed108(7, 850.0f + (i % 3) * 75.0f, 1100.0f + (i / 3) * 75.0f);
        seed108(12, 550.0f, 500.0f);
        seed108(5, 4550.0f, 2880.0f);
        seed108(18, 4850.0f, 2980.0f, 2);
    }
    if (pinit(108, &cb) != 0) { std::printf("init108 failed\n"); return 1; }
    SInitEvent initEvent108{108, &cb, false};
    pevent(108, EVENT_INIT, &initEvent108);
    for (int f108 = 0; f108 <= 1800; ++f108) {
        g.frame = f108;
        advanceWorld();
        if (f108 == 240) g.enemyUnits.clear();
        SUpdateEvent ev{f108};
        pevent(108, EVENT_UPDATE, &ev);
    }
    pevent(108, EVENT_RELEASE, &rel);
    prelease(108);
    int farMexOrders108 = 0;
    auto bo108 = g.buildingOrdersByDef.find(2);
    if (bo108 != g.buildingOrdersByDef.end()) farMexOrders108 = bo108->second;
    bool failedMex108 = g.logText.find("build task failed def=cormex") != std::string::npos;
    bool retreat108 = g.logText.find("builder retreat:") != std::string::npos;
    bool ok108 = g.badCommands == 0 && retreat108 && farMexOrders108 >= 1 &&
                 !failedMex108;
    std::printf("builder-retreat-task scenario: retreat=%d mexOrders=%d failed=%d bad=%d\n",
                int(retreat108), farMexOrders108, int(failedMex108), g.badCommands);
    ok = ok && ok108;

    // Scenario 109: base attack commits every combat unit, including units
    // holding guard orders, and splits them into multiple fighting groups
    // around the threat instead of one stacked blob.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid109 = 10900;
        auto seed109 = [&](int def, float x, float z, bool enemy = false) {
            Unit u; u.id = nid109++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth;
            u.team = enemy ? 2 : 1;
            if (enemy) g.enemyUnits[u.id] = u; else g.units[u.id] = u;
            return u.id;
        };
        int lab109 = seed109(3, 620.0f, 340.0f);
        for (int i = 0; i < 10; ++i) {
            int id = seed109(18, 360.0f + (i % 5) * 55.0f,
                             360.0f + (i / 5) * 65.0f);
            if (i < 2) g.units[id].guardTarget = lab109;
        }
        for (int i = 0; i < 5; ++i)
            seed109(18, 1360.0f + (i % 3) * 45.0f,
                    760.0f + (i / 3) * 45.0f, true); // real attack group near base
    }
    if (pinit(109, &cb) != 0) { std::printf("init109 failed\n"); return 1; }
    SInitEvent initEvent109{109, &cb, false};
    pevent(109, EVENT_INIT, &initEvent109);
    runFrames(109, 90);
    pevent(109, EVENT_RELEASE, &rel);
    prelease(109);
    int defended109 = 0;
    float maxClusterSpread109 = 0.0f;
    float farFromThreat109 = 0.0f;
    std::vector<std::pair<float, float>> defTargets109;
    for (int i = 0; i < 10; ++i) {
        int id = 10901 + i;
        auto fit = g.fightTargets.find(id);
        if (fit == g.fightTargets.end()) continue;
        defended109++;
        defTargets109.push_back(fit->second);
        float dx = fit->second.first - 1400.0f;
        float dz = fit->second.second - 800.0f;
        farFromThreat109 = std::max(farFromThreat109, std::sqrt(dx * dx + dz * dz));
    }
    for (size_t i = 0; i < defTargets109.size(); ++i)
        for (size_t j = i + 1; j < defTargets109.size(); ++j) {
            float dx = defTargets109[i].first - defTargets109[j].first;
            float dz = defTargets109[i].second - defTargets109[j].second;
            maxClusterSpread109 = std::max(maxClusterSpread109, std::sqrt(dx * dx + dz * dz));
        }
    bool fullDefLog109 = g.logText.find("defense dispatch: full") != std::string::npos;
    bool squads109 = maxLogFloat("squads=") >= 2.0f;
    bool ok109 = g.badCommands == 0 && defended109 == 10 && fullDefLog109 &&
                 squads109 && maxClusterSpread109 > 180.0f && farFromThreat109 > 120.0f;
    std::printf("base-full-defence scenario: defended=%d full=%d squadsLog=%d spread=%.0f far=%.0f bad=%d\n",
                defended109, int(fullDefLog109), int(squads109),
                maxClusterSpread109, farFromThreat109, g.badCommands);
    ok = ok && ok109;

    // Scenario 110: attackers move as multiple fighting groups. The main
    // squad focuses the target while the flank squad approaches its own anchor
    // around the target instead of stacking into the same blob.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid110 = 11000;
        for (int i = 0; i < 6; ++i) {
            Unit u; u.id = nid110++; u.def = 18;
            u.x = 1800.0f + (i % 3) * 48.0f;
            u.z = 1400.0f + (i / 3) * 48.0f;
            u.maxHealth = g.defs[18].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        }
        Unit foe110; foe110.id = 11090; foe110.def = 18;
        foe110.x = 4500.0f; foe110.z = 3200.0f;
        foe110.maxHealth = 180.0f; foe110.health = 180.0f; foe110.team = 2;
        g.enemyUnits[foe110.id] = foe110;
    }
    if (pinit(110, &cb) != 0) { std::printf("init110 failed\n"); return 1; }
    SInitEvent initEvent110{110, &cb, false};
    pevent(110, EVENT_INIT, &initEvent110);
    runFrames(110, 60);
    pevent(110, EVENT_RELEASE, &rel);
    prelease(110);
    size_t attackHits110 = 0;
    auto atc110 = g.attackTargetCounts.find(11090);
    if (atc110 != g.attackTargetCounts.end()) attackHits110 = atc110->second;
    float maxFlankSpread110 = 0.0f;
    float farFlank110 = 0.0f;
    std::vector<std::pair<float, float>> flankTargets110;
    for (const auto& kv : g.fightTargets) {
        if (kv.first == 10) continue;
        flankTargets110.push_back(kv.second);
        float dx = kv.second.first - 4500.0f;
        float dz = kv.second.second - 3200.0f;
        farFlank110 = std::max(farFlank110, std::sqrt(dx * dx + dz * dz));
    }
    for (size_t i = 0; i < flankTargets110.size(); ++i)
        for (size_t j = i + 1; j < flankTargets110.size(); ++j) {
            float dx = flankTargets110[i].first - flankTargets110[j].first;
            float dz = flankTargets110[i].second - flankTargets110[j].second;
            maxFlankSpread110 = std::max(maxFlankSpread110, std::sqrt(dx * dx + dz * dz));
        }
    bool attackSquads110 = maxLogFloat("squads=") >= 2.0f;
    bool ok110 = g.badCommands == 0 && attackHits110 >= 1 &&
                 flankTargets110.size() >= 2 && attackSquads110 &&
                 maxFlankSpread110 > 20.0f && farFlank110 > 120.0f &&
                 farFlank110 < 500.0f;
    std::printf("attack-fighting-groups scenario: focusHits=%zu flankOrders=%zu squadsLog=%d spread=%.0f far=%.0f bad=%d\n",
                attackHits110, flankTargets110.size(), int(attackSquads110),
                maxFlankSpread110, farFlank110, g.badCommands);
    ok = ok && ok110;

    // Scenario 111: outer extractor tower is still scheduled after the base
    // already has the maximum target number of defense towers (defGap == 0),
    // because a far extractor remains uncovered.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 100.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots = {512.0f, 50.0f, 512.0f, 640.0f, 50.0f, 512.0f,
               512.0f, 50.0f, 640.0f, 3200.0f, 50.0f, 2400.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid111 = 11100;
        auto seed111 = [&](int def, float x, float z) {
            Unit u; u.id = nid111++; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed111(3, 450.0f, 300.0f);
        seed111(13, 650.0f, 340.0f);
        seed111(16, 500.0f, 420.0f);
        seed111(31, 620.0f, 400.0f);
        seed111(12, 760.0f, 420.0f);
        for (int i = 0; i < 4; ++i) seed111(4, 700.0f + i * 60.0f, 300.0f);
        for (int i = 0; i < 4; ++i)
            seed111(23, 800.0f + (i % 2) * 70.0f, 400.0f + (i / 2) * 70.0f);
        for (int i = 0; i < 2; ++i) seed111(30, 1000.0f + i * 130.0f, 420.0f);
        for (int i = 0; i < 2; ++i) seed111(32, 1150.0f + i * 100.0f, 520.0f);
        for (int i = 0; i < 12; ++i)
            seed111(16, 480.0f + (i % 4) * 55.0f, 600.0f + (i / 4) * 55.0f);
        for (int i = 0; i < 24; ++i)
            seed111(7, 330.0f + (i % 6) * 95.0f, 320.0f + (i / 6) * 95.0f);
        for (int i = 0; i < 4; ++i)
            seed111(2, g.spots[i * 3], g.spots[i * 3 + 2]);
        seed111(2, 3200.0f, 2400.0f);
        for (int i = 0; i < 6; ++i)
            seed111(5, 304.0f + (i % 3) * 48.0f, 820.0f + (i / 3) * 48.0f);
    }
    if (pinit(111, &cb) != 0) { std::printf("init111 failed\n"); return 1; }
    SInitEvent initEvent111{111, &cb, false};
    pevent(111, EVENT_INIT, &initEvent111);
    runFrames(111, 1500);
    pevent(111, EVENT_RELEASE, &rel);
    prelease(111);
    int outerTowers111 = 0, totalDef111 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        bool defTower = (d == 7 || d == 19 || d == 59 || d == 71);
        if (defTower) totalDef111++;
        if (!defTower) continue;
        float dx = kv.second.x - 3200.0f, dz = kv.second.z - 2400.0f;
        if (std::sqrt(dx * dx + dz * dz) <= 650.0f) outerTowers111++;
    }
    bool outerLog111 = g.logText.find("outer tower:") != std::string::npos;
    bool ok111 = g.badCommands == 0 && outerTowers111 >= 1 &&
                 totalDef111 > 24 && outerLog111;
    std::printf("outer-tower-saturated-base scenario: outer=%d totalDef=%d logged=%d bad=%d\n",
                outerTowers111, totalDef111, int(outerLog111), g.badCommands);
    ok = ok && ok111;

    // Scenario 112: big-map economy-first opening. On a large map with many
    // metal spots, extractors and a second production line come online early
    // while the static tower count stays compact instead of building a wall
    // farm. The front-loaded opening should claim a large share of nearby
    // extractors in the first four minutes.
    g = World{};
    setupDefs();
    g.mapW = 14000.0f; g.mapH = 10000.0f;
    g.metalIncome = 40.0f; g.energyIncome = 600.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots.clear();
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 8; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 900.0f, 50.0f,
                                           500.0f + r * 850.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(112, &cb) != 0) { std::printf("init112 failed\n"); return 1; }
    SInitEvent initEvent112{112, &cb, false};
    pevent(112, EVENT_INIT, &initEvent112);
    runFrames(112, 7200);
    pevent(112, EVENT_RELEASE, &rel);
    prelease(112);
    int nMex112 = 0, nFac112 = 0, nDef112 = 0, farMex112 = 0, ctor112 = 0, nano112 = 0;
    for (auto& kv : g.units) {
        int d = kv.second.def;
        if (d == 2 || d == 29) {
            nMex112++;
            float fdx = kv.second.x - g.home[0], fdz = kv.second.z - g.home[2];
            if (std::sqrt(fdx * fdx + fdz * fdz) > 6200.0f)
                farMex112++;
        }
        if (d == 3) nFac112++;
        if (d == 5 || d == 39) ctor112++;
        if (d == 16) nano112++;
        if (d == 7 || d == 19 || d == 59 || d == 62 || d == 71 || d == 72)
            nDef112++;
    }
    bool ok112 = g.badCommands == 0 && nMex112 >= 20 && farMex112 >= 1 &&
                 nFac112 == 1 && ctor112 >= 6 && nano112 >= 2 &&
                 nDef112 >= 3 && nDef112 <= 8;
    std::printf("big-map-opening scenario: mex=%d far=%d factories=%d nano=%d ctor=%d def=%d bad=%d\n",
                nMex112, farMex112, nFac112, nano112, ctor112, nDef112, g.badCommands);
    ok = ok && ok112;

    // Scenario 113: the first air plant is built after T2 even when no four
    // nanos are clustered around the T2 lab. Previously nanoSupportReady
    // blocked the air plant forever, leaving no fighters against bombers.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed113 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[id] = u;
        };
        seed113(11300, 3, 420.0f, 320.0f);
        seed113(11301, 13, 600.0f, 340.0f);
        seed113(11302, 39, 300.0f, 500.0f);
        seed113(11303, 39, 340.0f, 500.0f);
        // Nanos far from the T2 lab (>390 elmos) so nanoSupportReady is false.
        for (int i = 0; i < 5; ++i)
            seed113(11310 + i, 16, 1800.0f + i * 60.0f, 1500.0f);
        for (int i = 0; i < 4; ++i)
            seed113(11320 + i, 2, g.spots[i * 3], g.spots[i * 3 + 2]);
    }
    if (pinit(113, &cb) != 0) { std::printf("init113 failed\n"); return 1; }
    SInitEvent initEvent113{113, &cb, false};
    pevent(113, EVENT_INIT, &initEvent113);
    runFrames(113, 600);
    pevent(113, EVENT_RELEASE, &rel);
    prelease(113);
    int airPlants113 = 0;
    for (auto& kv : g.units) if (kv.second.def == 24) airPlants113++;
    bool ok113 = g.badCommands == 0 && airPlants113 >= 1 &&
                 g.buildOrdersByDef[24] >= 1;
    std::printf("air-plant-no-nano-cluster scenario: airPlants=%d orders=%d bad=%d\n",
                airPlants113, g.buildOrdersByDef[24], g.badCommands);
    ok = ok && ok113;

    // Scenario 114: a T2 constructor upgrades a standing T1 extractor before
    // being consumed by routine opening construction; the upgrade is logged.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots = {300.0f, 50.0f, 300.0f, 520.0f, 50.0f, 420.0f,
               740.0f, 50.0f, 540.0f, 1450.0f, 50.0f, 1000.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed114 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[id] = u;
        };
        seed114(11400, 3, 420.0f, 320.0f);
        seed114(11401, 13, 620.0f, 340.0f);
        seed114(11402, 2, 300.0f, 300.0f);
        seed114(11403, 39, 360.0f, 410.0f);
    }
    if (pinit(114, &cb) != 0) { std::printf("init114 failed\n"); return 1; }
    SInitEvent initEvent114{114, &cb, false};
    pevent(114, EVENT_INIT, &initEvent114);
    runFrames(114, 420);
    pevent(114, EVENT_RELEASE, &rel);
    prelease(114);
    int moho114 = 0;
    for (auto& kv : g.units) if (kv.second.def == 29) moho114++;
    bool upgradeLog114 = g.logText.find("mex upgrade:") != std::string::npos;
    bool ok114 = g.badCommands == 0 && g.buildOrdersByDef[29] >= 1 &&
                 moho114 >= 1 && upgradeLog114;
    std::printf("mex-upgrade-priority scenario: orders=%d moho=%d logged=%d bad=%d\n",
                g.buildOrdersByDef[29], moho114, int(upgradeLog114), g.badCommands);
    ok = ok && ok114;

    // Scenario 115: the first air plant starts after completed T2 even while
    // an enemy ground unit is near the base (previously groundThreatNearBase
    // gated air-plant construction and left no fighters against bombers).
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed115 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[id] = u;
        };
        seed115(11500, 3, 420.0f, 320.0f);
        seed115(11501, 13, 640.0f, 340.0f); // completed T2 lab
        seed115(11502, 5, 500.0f, 450.0f);
        for (int i = 0; i < 4; ++i)
            seed115(11510 + i, 2, g.spots[i * 3], g.spots[i * 3 + 2]);
        Unit foe;
        foe.id = 11590; foe.def = 18; foe.x = 1300.0f; foe.z = 900.0f;
        foe.maxHealth = 180.0f; foe.health = 180.0f; foe.team = 2;
        g.enemyUnits[foe.id] = foe;
    }
    if (pinit(115, &cb) != 0) { std::printf("init115 failed\n"); return 1; }
    SInitEvent initEvent115{115, &cb, false};
    pevent(115, EVENT_INIT, &initEvent115);
    runFrames(115, 600);
    pevent(115, EVENT_RELEASE, &rel);
    prelease(115);
    int airPlants115 = 0;
    for (auto& kv : g.units) if (kv.second.def == 24) airPlants115++;
    bool ok115 = g.badCommands == 0 && g.buildOrdersByDef[24] >= 1 &&
                 airPlants115 >= 1;
    std::printf("air-plant-under-ground-threat scenario: orders=%d plants=%d bad=%d\n",
                g.buildOrdersByDef[24], airPlants115, g.badCommands);
    ok = ok && ok115;

    // Scenario 116: a completed T2 lab produces a T2 constructor which then
    // upgrades a standing T1 extractor to Moho.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots = {300.0f, 50.0f, 300.0f, 520.0f, 50.0f, 420.0f,
               740.0f, 50.0f, 540.0f, 1450.0f, 50.0f, 1000.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed116 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[id] = u;
        };
        seed116(11600, 13, 620.0f, 340.0f); // completed T2 lab, no T2 ctor seeded
        seed116(11601, 2, 300.0f, 300.0f);
    }
    if (pinit(116, &cb) != 0) { std::printf("init116 failed\n"); return 1; }
    SInitEvent initEvent116{116, &cb, false};
    pevent(116, EVENT_INIT, &initEvent116);
    runFrames(116, 420);
    pevent(116, EVENT_RELEASE, &rel);
    prelease(116);
    int moho116 = 0;
    for (auto& kv : g.units) if (kv.second.def == 29) moho116++;
    bool upgradeLog116 = g.logText.find("mex upgrade:") != std::string::npos;
    bool ok116 = g.badCommands == 0 && g.buildOrdersByDef[39] >= 1 &&
                 g.buildOrdersByDef[29] >= 1 && moho116 >= 1 && upgradeLog116;
    std::printf("t2-ctor-moho-chain scenario: t2ctorOrders=%d mohoOrders=%d moho=%d logged=%d bad=%d\n",
                g.buildOrdersByDef[39], g.buildOrdersByDef[29], moho116,
                int(upgradeLog116), g.badCommands);
    ok = ok && ok116;

    // Scenario 117: a lone weak raider near the base must not stop/clear a
    // queued constructor head; the lab finishes it and defender production
    // continues (constructors may resume once towers cover the raid).
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit lab;
        lab.id = 6300; lab.def = 3; lab.x = 420.0f; lab.z = 320.0f;
        lab.maxHealth = g.defs[3].health; lab.health = lab.maxHealth; lab.team = 1;
        g.units[lab.id] = lab;
        Unit foe;
        foe.id = 11790; foe.def = 6; foe.x = 620.0f; foe.z = 600.0f;
        foe.maxHealth = g.defs[6].health; foe.health = foe.maxHealth; foe.team = 2;
        g.enemyUnits[foe.id] = foe;
    }
    g.factoryQueue.push_back({6300, 5});
    g.factoryFinish[6300] = 180;
    if (pinit(117, &cb) != 0) { std::printf("init117 failed\n"); return 1; }
    SInitEvent initEvent117{117, &cb, false};
    pevent(117, EVENT_INIT, &initEvent117);
    runFrames(117, 420);
    pevent(117, EVENT_RELEASE, &rel);
    prelease(117);
    int ctorOrders117 = g.buildOrdersByDef[5] + g.buildOrdersByDef[39];
    int combatOrders117 = g.buildOrdersByDef[6] + g.buildOrdersByDef[17] +
                          g.buildOrdersByDef[18] + g.buildOrdersByDef[15];
    bool ok117 = g.badCommands == 0 && g.stopOrders == 0 &&
                 combatOrders117 >= 1;
    std::printf("small-raid-no-queue-clear scenario: stops=%d ctorOrders=%d combatOrders=%d bad=%d\n",
                g.stopOrders, ctorOrders117, combatOrders117, g.badCommands);
    ok = ok && ok117;

    // Scenario 118: map-share pressure and the builder market summary. With
    // visible enemy extractors far ahead of our own count, expansion pressure
    // is logged above 1 and the idle builder market logs category picks.
    g = World{};
    setupDefs();
    g.mapW = 14000.0f; g.mapH = 10000.0f;
    g.metalIncome = 40.0f; g.energyIncome = 600.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots.clear();
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 8; ++c)
            g.spots.insert(g.spots.end(), {600.0f + c * 900.0f, 50.0f,
                                           500.0f + r * 850.0f});
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    for (int i = 0; i < 10; ++i) {
        Unit foe;
        foe.id = 11800 + i; foe.def = 2;
        foe.x = 11800.0f + (i % 5) * 130.0f;
        foe.z = 7800.0f + (i / 5) * 120.0f;
        foe.maxHealth = 100.0f; foe.health = 100.0f; foe.team = 2;
        g.enemyUnits[foe.id] = foe;
    }
    if (pinit(118, &cb) != 0) { std::printf("init118 failed\n"); return 1; }
    SInitEvent initEvent118{118, &cb, false};
    pevent(118, EVENT_INIT, &initEvent118);
    runFrames(118, 3000);
    pevent(118, EVENT_RELEASE, &rel);
    prelease(118);
    int ownMex118 = 0;
    for (auto& kv : g.units) if (kv.second.def == 2 || kv.second.def == 29) ownMex118++;
    bool mapLog118 = g.logText.find("map share:") != std::string::npos;
    bool marketLog118 = g.logText.find("market: picks=") != std::string::npos;
    bool squadLog118 = g.logText.find("squad state:") != std::string::npos;
    bool priceLog118 = g.logText.find("price context:") != std::string::npos;
    bool expLog118 = g.logText.find("expansion ledger:") != std::string::npos;
    bool fieldsLog118 = g.logText.find("fields:") != std::string::npos;
    bool enemyEconLog118 = g.logText.find("enemy economy:") != std::string::npos;
    bool strategyLog118 = g.logText.find("strategy:") != std::string::npos;
    bool siteLog118 = g.logText.find("site: new ") != std::string::npos;
    bool expansionPickLog118 = g.logText.find("expansion: pick ") != std::string::npos;
    float mapSharePressure118 = maxLogFloat("pressure=");
    bool siteCounters118 = g.logText.find("dedupe=") != std::string::npos;
    bool energyMarket118 = g.logText.find("energy market:") != std::string::npos;
    bool factoryFloor118 = g.logText.find("factory floor:") != std::string::npos;
    bool factoryQueue118 = g.logText.find("factory queue:") != std::string::npos;
    bool squadAssess118 = g.logText.find("squad assess:") != std::string::npos;
    bool defensePlan118 = g.logText.find("defense plan:") != std::string::npos;
    bool airPlantVal118 = g.logText.find("air plant value:") != std::string::npos;
    bool perfLog118 = g.logText.find("perf:") != std::string::npos;
    bool statusLog118 = g.logText.find("status:") != std::string::npos;
    bool frontLog118 = g.logText.find("front:") != std::string::npos;
    bool ok118 = g.badCommands == 0 && ownMex118 >= 6 && mapLog118 &&
                 marketLog118 && squadLog118 && priceLog118 && expLog118 &&
                 fieldsLog118 && enemyEconLog118 && strategyLog118 &&
                 siteLog118 && expansionPickLog118 && siteCounters118 &&
                 energyMarket118 && factoryFloor118 && factoryQueue118 &&
                 squadAssess118 && defensePlan118 && airPlantVal118 &&
                 perfLog118 && statusLog118 && frontLog118 &&
                 mapSharePressure118 > 1.01f;
    std::printf("market-map-share scenario: mex=%d mapLog=%d marketLog=%d squadLog=%d priceLog=%d expLog=%d fieldsLog=%d econLog=%d stratLog=%d siteLog=%d pickLog=%d energyLog=%d floorLog=%d queueLog=%d pressure=%.2f bad=%d\n",
                ownMex118, int(mapLog118), int(marketLog118), int(squadLog118),
                int(priceLog118), int(expLog118), int(fieldsLog118),
                int(enemyEconLog118), int(strategyLog118), int(siteLog118),
                int(expansionPickLog118), int(energyMarket118),
                int(factoryFloor118), int(factoryQueue118),
                mapSharePressure118, g.badCommands);
    ok = ok && ok118;

    // Scenario 119: air wing massing. One strike aircraft is not committed
    // alone against an enemy position; the air wing holds and logs until the
    // minimum wing size is available.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed119 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        for (int i = 0; i < 5; ++i)
            seed119(11900 + i, 18, 360.0f + (i % 3) * 35.0f,
                    360.0f + (i / 3) * 35.0f, 1);
        seed119(11910, 28, 520.0f, 480.0f, 1); // single strike aircraft
        seed119(11990, 2, 2200.0f, 1700.0f, 2); // distant enemy economy
    }
    if (pinit(119, &cb) != 0) { std::printf("init119 failed\n"); return 1; }
    SInitEvent initEvent119{119, &cb, false};
    pevent(119, EVENT_INIT, &initEvent119);
    runFrames(119, 1500);
    pevent(119, EVENT_RELEASE, &rel);
    prelease(119);
    bool wingLog119 = g.logText.find("air wing:") != std::string::npos &&
                      g.logText.find("strike=1") != std::string::npos;
    bool ok119 = g.badCommands == 0 && wingLog119;
    std::printf("air-wing-massing scenario: wingLog=%d bad=%d\n",
                int(wingLog119), g.badCommands);
    ok = ok && ok119;

    // Scenario 120: remembered enemy mobile group. A visible enemy
    // constructor leaves LOS; its last-seen group remains in intel memory so
    // arrival/raid/defense pricing still knows about it.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 60.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        Unit foe;
        foe.id = 12090; foe.def = 5; foe.x = 3600.0f; foe.z = 2600.0f;
        foe.maxHealth = g.defs[5].health; foe.health = foe.maxHealth; foe.team = 2;
        g.enemyUnits[foe.id] = foe;
    }
    if (pinit(120, &cb) != 0) { std::printf("init120 failed\n"); return 1; }
    SInitEvent initEvent120{120, &cb, false};
    pevent(120, EVENT_INIT, &initEvent120);
    for (int f120 = 0; f120 <= 1200; ++f120) {
        g.frame = f120;
        advanceWorld();
        if (f120 == 90) g.enemyUnits.clear();
        SUpdateEvent ev{f120};
        pevent(120, EVENT_UPDATE, &ev);
    }
    pevent(120, EVENT_RELEASE, &rel);
    prelease(120);
    bool intelLog120 = g.logText.find("intel memory:") != std::string::npos &&
                       g.logText.find("groups=1 visible=0") != std::string::npos;
    bool ok120 = g.badCommands == 0 && intelLog120;
    std::printf("enemy-mobile-memory scenario: intelLog=%d bad=%d\n",
                int(intelLog120), g.badCommands);
    ok = ok && ok120;

    // Scenario 121: a lone raider near an outer route triggers only a local
    // response; main army stays on posture, builders keep constructing, and
    // production/queue accounting does not freeze.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots = {500.0f,50.0f,500.0f, 900.0f,50.0f,700.0f, 1500.0f,50.0f,900.0f, 2200.0f,50.0f,1400.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed121 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed121(12100, 3, 420.0f, 320.0f, 1);
        seed121(12101, 4, 800.0f, 300.0f, 1);
        for (int i = 0; i < 2; ++i) seed121(12102 + i, 5, 500.0f, 500.0f + i * 40.0f, 1);
        for (int i = 0; i < 8; ++i)
            seed121(12110 + i, 6, 2500.0f + (i % 4) * 30.0f,
                    1900.0f + (i / 4) * 30.0f, 1);
        seed121(12190, 18, 1400.0f, 1000.0f, 2);
    }
    if (pinit(121, &cb) != 0) { std::printf("init121 failed\n"); return 1; }
    SInitEvent initEvent121{121, &cb, false};
    pevent(121, EVENT_INIT, &initEvent121);
    runFrames(121, 1200);
    pevent(121, EVENT_RELEASE, &rel);
    prelease(121);
    bool localLog121 = g.logText.find("defense dispatch: local") != std::string::npos;
    bool fullLog121 = g.logText.find("defense dispatch: full") != std::string::npos;
    bool build121 = false;
    for (const auto& kv : g.buildOrdersByDef) if (kv.second > 0) build121 = true;
    bool status121 = g.logText.find("status:") != std::string::npos;
    bool ok121 = g.badCommands == 0 && localLog121 && !fullLog121 && build121 && status121;
    std::printf("lone-raid-local scenario: local=%d full=%d build=%d status=%d bad=%d\n",
                int(localLog121), int(fullLog121), int(build121), int(status121), g.badCommands);
    ok = ok && ok121;

    // Scenario 122: allied fortification. An ally's forward defensive cluster
    // pulls our builders to fortify that point (logged ally fortify), while
    // our own economy keeps running.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 100.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed122 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u;
            else if (team == 0) g.allyUnits[id] = u;
            else g.enemyUnits[id] = u;
        };
        seed122(12200, 3, 420.0f, 320.0f, 1);
        seed122(12201, 13, 700.0f, 320.0f, 1);
        for (int i = 0; i < 4; ++i) seed122(12210 + i, 4, 800.0f + i * 70.0f, 400.0f, 1);
        for (int i = 0; i < 2; ++i) seed122(12220 + i, 5, 400.0f + i * 50.0f, 650.0f, 1);
        seed122(12230, 16, 760.0f, 560.0f, 1);
        // Ally defensive cluster toward the enemy side of the map.
        seed122(12290, 7, 2600.0f, 2000.0f, 0);
        seed122(12291, 7, 2680.0f, 2000.0f, 0);
        seed122(12292, 3, 2550.0f, 1900.0f, 0);
    }
    if (pinit(122, &cb) != 0) { std::printf("init122 failed\n"); return 1; }
    SInitEvent initEvent122{122, &cb, false};
    pevent(122, EVENT_INIT, &initEvent122);
    runFrames(122, 1500);
    pevent(122, EVENT_RELEASE, &rel);
    prelease(122);
    int allyFortifyTowers = 0;
    for (const auto& kv : g.units) {
        if (kv.second.def != 7 && kv.second.def != 59 && kv.second.def != 19) continue;
        float dx = kv.second.x - 2600.0f, dz = kv.second.z - 2000.0f;
        if (std::sqrt(dx * dx + dz * dz) < 900.0f) allyFortifyTowers++;
    }
    bool allyFortifyLog122 = g.logText.find("ally fortify:") != std::string::npos;
    bool frontAlly122 = g.logText.find("front:") != std::string::npos &&
                        g.logText.find("allyDefClusters=") != std::string::npos;
    bool ok122 = g.badCommands == 0 && allyFortifyTowers >= 1 &&
                 allyFortifyLog122 && frontAlly122;
    std::printf("ally-fortify scenario: towers=%d log=%d front=%d bad=%d\n",
                allyFortifyTowers, int(allyFortifyLog122), int(frontAlly122), g.badCommands);
    ok = ok && ok122;

    // Scenario 123: map-based forward staging. With no visible enemy, the army
    // gathers at a forward map centre/choke point rather than sitting at home.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    for (int i = 0; i < 8; ++i) {
        Unit u; u.id = 12300 + i; u.def = 6;
        u.x = 360.0f + (i % 4) * 30.0f; u.z = 360.0f + (i / 4) * 30.0f;
        u.maxHealth = g.defs[6].health; u.health = u.maxHealth; u.team = 1;
        g.units[u.id] = u;
    }
    if (pinit(123, &cb) != 0) { std::printf("init123 failed\n"); return 1; }
    SInitEvent initEvent123{123, &cb, false};
    pevent(123, EVENT_INIT, &initEvent123);
    runFrames(123, 900);
    pevent(123, EVENT_RELEASE, &rel);
    prelease(123);
    bool frontLog123 = g.logText.find("front:") != std::string::npos;
    bool forward123 = false;
    for (int i = 0; i < 8; ++i) {
        auto fit = g.fightTargets.find(12300 + i);
        if (fit == g.fightTargets.end()) continue;
        float dHome = std::sqrt((fit->second.first - 200.0f) * (fit->second.first - 200.0f) +
                                (fit->second.second - 200.0f) * (fit->second.second - 200.0f));
        if (dHome > 1500.0f) forward123 = true;
    }
    bool ok123 = g.badCommands == 0 && frontLog123 && forward123;
    std::printf("front-staging scenario: frontLog=%d forward=%d bad=%d\n",
                int(frontLog123), int(forward123), g.badCommands);
    ok = ok && ok123;

    // Scenario 124: outmassed main army holds while a raider pack targets
    // static enemy economy instead of chasing mobile support/resurrect bots.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed124 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        for (int i = 0; i < 4; ++i) seed124(12400 + i, 6, 1000.0f + i * 20.0f, 1000.0f, 1);
        for (int i = 0; i < 14; ++i)
            seed124(12420 + i, 6, 4300.0f + i * 15.0f, 3200.0f, 2);
        seed124(12490, 43, 1250.0f, 1080.0f, 2); // mobile resurrect support
        seed124(12491, 2, 3000.0f, 2400.0f, 2);  // static extractor
        seed124(12492, 4, 3080.0f, 2460.0f, 2);  // static solar
    }
    if (pinit(124, &cb) != 0) { std::printf("init124 failed\n"); return 1; }
    SInitEvent initEvent124{124, &cb, false};
    pevent(124, EVENT_INIT, &initEvent124);
    runFrames(124, 2100);
    pevent(124, EVENT_RELEASE, &rel);
    prelease(124);
    bool massingLog124 = g.logText.find("massing:") != std::string::npos;
    bool raidChose124 = g.logText.find("raid target: chose") != std::string::npos;
    bool raidSupport124 = g.logText.find("raid target: chose armrectr") != std::string::npos;
    int movedRaider124 = 0;
    for (const auto& kv : g.units) {
        if (kv.second.def != 6) continue;
        auto ft = g.fightTargets.find(kv.second.id);
        if (ft != g.fightTargets.end() &&
            std::hypot(ft->second.first - 3040.0f, ft->second.second - 2430.0f) < 600.0f)
            movedRaider124++;
    }
    bool ok124 = g.badCommands == 0 && massingLog124 && raidChose124 &&
                 !raidSupport124 && movedRaider124 >= 1;
    std::printf("massing-raid-economy scenario: massing=%d raid=%d support=%d moved=%d bad=%d\n",
                int(massingLog124), int(raidChose124), int(raidSupport124),
                movedRaider124, g.badCommands);
    ok = ok && ok124;

    // Scenario 125: a losing field squad falls back to a rearward own tower
    // instead of staging back toward the enemy.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed125 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed125(12501, 3, 460.0f, 340.0f, 1);
        seed125(12502, 7, 1600.0f, 1250.0f, 1);
        for (int i = 0; i < 4; ++i)
            seed125(12510 + i, 6, 2450.0f + i * 20.0f, 1750.0f, 1);
        for (int i = 0; i < 2; ++i)
            seed125(12520 + i, 6, 2750.0f + i * 25.0f, 1950.0f, 2);
    }
    if (pinit(125, &cb) != 0) { std::printf("init125 failed\n"); return 1; }
    SInitEvent initEvent125{125, &cb, false};
    pevent(125, EVENT_INIT, &initEvent125);
    for (int f125 = 0; f125 <= 240; ++f125) {
        g.frame = f125;
        advanceWorld();
        if (f125 == 60) {
            for (int i = 2; i < 16; ++i) {
                Unit e; e.id = 12520 + i; e.def = 6;
                e.x = 2720.0f + (i % 4) * 25.0f;
                e.z = 1930.0f + (i / 4) * 25.0f;
                e.maxHealth = g.defs[6].health; e.health = e.maxHealth; e.team = 2;
                g.enemyUnits[e.id] = e;
            }
        }
        SUpdateEvent ev{f125};
        pevent(125, EVENT_UPDATE, &ev);
    }
    pevent(125, EVENT_RELEASE, &rel);
    prelease(125);
    bool retreatLog125 =
        g.logText.find("retreat: regroup at (1600,1250) tower=1") != std::string::npos;
    int nearTower125 = 0;
    for (const auto& kv : g.units) {
        if (kv.second.def != 6) continue;
        auto ft = g.fightTargets.find(kv.second.id);
        if (ft != g.fightTargets.end() &&
            std::hypot(ft->second.first - 1600.0f, ft->second.second - 1250.0f) < 500.0f)
            nearTower125++;
    }
    bool ok125 = g.badCommands == 0 && retreatLog125 && nearTower125 >= 1;
    std::printf("retreat-to-tower scenario: retreat=%d nearTower=%d bad=%d\n",
                int(retreatLog125), nearTower125, g.badCommands);
    ok = ok && ok125;

    // Scenario 126: a nanite tower in reach of an actively producing factory
    // pulls off unfinished base construction and assists the factory queue.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed126 = [&](int id, int def, float x, float z, bool built) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            u.beingBuilt = built;
            g.units[id] = u;
        };
        seed126(12601, 3, 600.0f, 500.0f, false);
        seed126(12602, 16, 760.0f, 560.0f, false);
        seed126(12603, 4, 820.0f, 620.0f, true);
    }
    if (pinit(126, &cb) != 0) { std::printf("init126 failed\n"); return 1; }
    SInitEvent initEvent126{126, &cb, false};
    pevent(126, EVENT_INIT, &initEvent126);
    runFrames(126, 180);
    pevent(126, EVENT_RELEASE, &rel);
    prelease(126);
    int nanoGuard126 = -1;
    auto nit126 = g.units.find(12602);
    if (nit126 != g.units.end()) nanoGuard126 = nit126->second.guardTarget;
    bool ok126 = g.badCommands == 0 && nanoGuard126 == 12601 &&
                 g.factoryQueue.size() >= 1;
    std::printf("nano-factory-support scenario: nanoGuard=%d factory=%d queued=%zu bad=%d\n",
                nanoGuard126, int(nanoGuard126 == 12601), g.factoryQueue.size(),
                g.badCommands);
    ok = ok && ok126;

    // Scenario 127: air strikes pick static enemy economy over a visible cheap
    // mobile raider instead of burning sorties on 43-metal chaff.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed127 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed127(12700 + i, 28, 420.0f + i * 25.0f, 320.0f, 1);
        seed127(12790, 6, 1300.0f, 900.0f, 2);   // cheap mobile raider
        seed127(12791, 2, 3200.0f, 2400.0f, 2);  // static economy
        seed127(12792, 4, 3280.0f, 2460.0f, 2);
    }
    if (pinit(127, &cb) != 0) { std::printf("init127 failed\n"); return 1; }
    SInitEvent initEvent127{127, &cb, false};
    pevent(127, EVENT_INIT, &initEvent127);
    runFrames(127, 180);
    pevent(127, EVENT_RELEASE, &rel);
    prelease(127);
    int ecoHits127 = 0, thrashHits127 = 0;
    auto h127a = g.attackTargetCounts.find(12791);
    if (h127a != g.attackTargetCounts.end()) ecoHits127 += h127a->second;
    auto h127b = g.attackTargetCounts.find(12792);
    if (h127b != g.attackTargetCounts.end()) ecoHits127 += h127b->second;
    auto h127c = g.attackTargetCounts.find(12790);
    if (h127c != g.attackTargetCounts.end()) thrashHits127 = h127c->second;
    bool airLog127 = g.logText.find("air target:") != std::string::npos &&
                     (g.logText.find("air target: armmex") != std::string::npos ||
                      g.logText.find("air target: armsolar") != std::string::npos);
    bool ok127 = g.badCommands == 0 && ecoHits127 >= 1 && thrashHits127 == 0 &&
                 airLog127;
    std::printf("air-economy-target scenario: ecoHits=%d raiderHits=%d logged=%d bad=%d\n",
                ecoHits127, thrashHits127, int(airLog127), g.badCommands);
    ok = ok && ok127;

    // Scenario 128: when enemy economy is unknown, one fast raider makes a
    // recon trip to an unobserved enemy-half metal spot.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.factoryBuildFrames = 3000;
    g.spots = {500.0f, 50.0f, 500.0f, 900.0f, 50.0f, 500.0f,
               1300.0f, 50.0f, 500.0f, 500.0f, 50.0f, 900.0f,
               900.0f, 50.0f, 900.0f, 1300.0f, 50.0f, 900.0f,
               500.0f, 50.0f, 1300.0f, 900.0f, 50.0f, 1300.0f,
               1300.0f, 50.0f, 1300.0f, 1700.0f, 50.0f, 900.0f,
               4800.0f, 50.0f, 3500.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed128 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        seed128(12800, 6, 420.0f, 320.0f, 1);
        seed128(12801, 6, 450.0f, 320.0f, 1);
        seed128(12890, 6, 2800.0f, 2000.0f, 2); // visible, no enemy economy
    }
    if (pinit(128, &cb) != 0) { std::printf("init128 failed\n"); return 1; }
    SInitEvent initEvent128{128, &cb, false};
    pevent(128, EVENT_INIT, &initEvent128);
    runFrames(128, 1260);
    pevent(128, EVENT_RELEASE, &rel);
    prelease(128);
    bool reconLog128 = g.logText.find("scout target: recon spot at (4800,3500)") != std::string::npos;
    int reconMove128 = 0;
    for (int i = 0; i < 2; ++i) {
        auto ft = g.fightTargets.find(12800 + i);
        if (ft != g.fightTargets.end() &&
            std::hypot(ft->second.first - 4800.0f, ft->second.second - 3500.0f) < 500.0f)
            reconMove128++;
    }
    bool ok128 = g.badCommands == 0 && reconLog128 && reconMove128 >= 1;
    std::printf("recon-scout scenario: logged=%d moved=%d bad=%d\n",
                int(reconLog128), reconMove128, g.badCommands);
    ok = ok && ok128;

    // Scenario 129: a resurrection support bot with nothing to raise scavenges
    // a far wreck field around the fighting army.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.features.clear();
    g.features[1291] = {1291, 1, 3000.0f, 2200.0f, true, 90.0f, 1.0f, -1};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed129 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[id] = u;
        };
        seed129(12901, 43, 650.0f, 500.0f);
        seed129(12910, 6, 2980.0f, 2200.0f);
        seed129(12911, 6, 3020.0f, 2220.0f);
    }
    if (pinit(129, &cb) != 0) { std::printf("init129 failed\n"); return 1; }
    SInitEvent initEvent129{129, &cb, false};
    pevent(129, EVENT_INIT, &initEvent129);
    runFrames(129, 120);
    pevent(129, EVENT_RELEASE, &rel);
    prelease(129);
    bool fieldLog129 = g.logText.find("field reclaim:") != std::string::npos;
    bool ok129 = g.badCommands == 0 && g.reclaimOrders >= 1 && fieldLog129;
    std::printf("rez-field-scavenge scenario: reclaim=%d logged=%d bad=%d\n",
                g.reclaimOrders, int(fieldLog129), g.badCommands);
    ok = ok && ok129;

    // Scenario 130: with only a cheap mobile raider visible and no known
    // economy, strike aircraft hold at home instead of chasing chaff.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed130 = [&](int id, int def, float x, float z, int team) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = team;
            if (team == 1) g.units[id] = u; else g.enemyUnits[id] = u;
        };
        for (int i = 0; i < 4; ++i)
            seed130(13000 + i, 28, 420.0f + i * 25.0f, 320.0f, 1);
        seed130(13090, 6, 1300.0f, 900.0f, 2);
    }
    if (pinit(130, &cb) != 0) { std::printf("init130 failed\n"); return 1; }
    SInitEvent initEvent130{130, &cb, false};
    pevent(130, EVENT_INIT, &initEvent130);
    runFrames(130, 180);
    pevent(130, EVENT_RELEASE, &rel);
    prelease(130);
    int chaffHits130 = 0;
    auto h130 = g.attackTargetCounts.find(13090);
    if (h130 != g.attackTargetCounts.end()) chaffHits130 = h130->second;
    bool held130 = g.logText.find("air strike held:") != std::string::npos;
    bool ok130 = g.badCommands == 0 && chaffHits130 == 0 && held130;
    std::printf("air-hold-cheap scenario: chaffHits=%d held=%d bad=%d\n",
                chaffHits130, int(held130), g.badCommands);
    ok = ok && ok130;

    // Scenario 131: early wind/energy-storage startup. High wind builds wind
    // turbines and one Energy Storage near the grid; no second T1 land lab.
    g = World{};
    setupDefs();
    g.defs[75] = {"armestor", 250, 0, 0, false, false, 0, 0, 0, 0, 0, 0, {}};
    g.defs[75].health = 420.0f;
    g.defs[1].builds.push_back(75);
    g.defs[5].builds.push_back(75);
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.minWind = 8.0f; g.maxWind = 14.0f;
    g.metalIncome = 80.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    if (pinit(131, &cb) != 0) { std::printf("init131 failed\n"); return 1; }
    SInitEvent initEvent131{131, &cb, false};
    pevent(131, EVENT_INIT, &initEvent131);
    runFrames(131, 1800);
    pevent(131, EVENT_RELEASE, &rel);
    prelease(131);
    int nWind131 = 0, nStore131 = 0, nMex131 = 0, nLab131 = 0, nSolar131 = 0;
    for (const auto& kv : g.units) {
        if (kv.second.def == 58) nWind131++;
        if (kv.second.def == 75) nStore131++;
        if (kv.second.def == 2) nMex131++;
        if (kv.second.def == 3) nLab131++;
        if (kv.second.def == 4) nSolar131++;
    }
    bool ok131 = g.badCommands == 0 && nWind131 >= 6 && nStore131 >= 1 &&
                 nMex131 >= 3 && nLab131 == 1 && nSolar131 == 0;
    std::printf("energy-storage-startup scenario: wind=%d storage=%d mex=%d lab=%d solar=%d bad=%d\n",
                nWind131, nStore131, nMex131, nLab131, nSolar131, g.badCommands);
    ok = ok && ok131;

    // Scenario 132: T2 metal-bank transition. With a completed T2 lab and low
    // stored metal, spare T1 solar collectors and the T1 lab are reclaimed to
    // fund the first T2 constructor.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 400.0f;
    g.metalCurrent = 500.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed132 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[id] = u;
        };
        seed132(13201, 3, 420.0f, 320.0f);
        seed132(13202, 13, 650.0f, 360.0f);
        seed132(13203, 39, 520.0f, 420.0f);
        for (int i = 0; i < 4; ++i)
            seed132(13210 + i, 4, 800.0f + i * 70.0f, 320.0f);
        for (int i = 0; i < 4; ++i)
            seed132(13220 + i, 2, 500.0f + i * 90.0f, 520.0f);
    }
    if (pinit(132, &cb) != 0) { std::printf("init132 failed\n"); return 1; }
    SInitEvent initEvent132{132, &cb, false};
    pevent(132, EVENT_INIT, &initEvent132);
    runFrames(132, 120);
    pevent(132, EVENT_RELEASE, &rel);
    prelease(132);
    bool bankLog132 = g.logText.find("bank=1") != std::string::npos;
    bool labReclaim132 = g.logText.find("-> armlab") != std::string::npos;
    bool ok132 = g.badCommands == 0 && g.reclaimOrders >= 1 &&
                 bankLog132 && labReclaim132;
    std::printf("t2-bank-transition scenario: reclaim=%d bankLog=%d lab=%d bad=%d\n",
                g.reclaimOrders, int(bankLog132), int(labReclaim132), g.badCommands);
    ok = ok && ok132;

    // Scenario 133: T1 constructors assist the T2 constructor during a mex
    // upgrade so the Moho completes rapidly.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 120.0f; g.energyIncome = 500.0f;
    g.metalCurrent = 900.0f; g.energyCurrent = 900.0f;
    g.spots = {320.0f, 50.0f, 320.0f, 520.0f, 50.0f, 420.0f,
               740.0f, 50.0f, 540.0f};
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        auto seed133 = [&](int id, int def, float x, float z) {
            Unit u; u.id = id; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[id] = u;
        };
        seed133(13301, 3, 480.0f, 320.0f);
        seed133(13302, 13, 720.0f, 340.0f);
        seed133(13303, 39, 400.0f, 420.0f);
        seed133(13304, 5, 460.0f, 480.0f);
        seed133(13305, 2, 320.0f, 320.0f);
    }
    if (pinit(133, &cb) != 0) { std::printf("init133 failed\n"); return 1; }
    SInitEvent initEvent133{133, &cb, false};
    pevent(133, EVENT_INIT, &initEvent133);
    runFrames(133, 120);
    pevent(133, EVENT_RELEASE, &rel);
    prelease(133);
    int helperGuard133 = -1;
    auto hit133 = g.units.find(13304);
    if (hit133 != g.units.end()) helperGuard133 = hit133->second.guardTarget;
    bool assistLog133 = g.logText.find("mex assist:") != std::string::npos;
    bool ok133 = g.badCommands == 0 && helperGuard133 == 13303 && assistLog133;
    std::printf("t2-mex-assist scenario: guard=%d assistLog=%d bad=%d\n",
                helperGuard133, int(assistLog133), g.badCommands);
    ok = ok && ok133;

    // Scenario 134: advanced fusion waits for heavy build power (20 turrets /
    // ~4000 BP); with only two construction turrets it must not start.
    g = World{};
    setupDefs();
    g.mapW = 6000.0f; g.mapH = 4500.0f;
    g.metalIncome = 260.0f; g.energyIncome = 5000.0f;
    g.metalCurrent = 800.0f; g.energyCurrent = 900.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    {
        int nid134 = 1000;
        auto seed134 = [&](int def, float x, float z) {
            Unit u; u.id = nid134++; u.def = def; u.x = x; u.y = 50.0f; u.z = z;
            u.maxHealth = g.defs[def].health; u.health = u.maxHealth; u.team = 1;
            g.units[u.id] = u;
        };
        seed134(3, 420.0f, 320.0f);
        seed134(13, 650.0f, 360.0f);
        for (int i = 0; i < 2; ++i) seed134(30, 900.0f + i * 140.0f, 520.0f);
        for (int i = 0; i < 4; ++i) seed134(32, 1300.0f + i * 100.0f, 700.0f);
        for (int i = 0; i < 2; ++i) seed134(16, 560.0f + i * 55.0f, 600.0f);
        for (int i = 0; i < 4; ++i) seed134(2, 500.0f + i * 120.0f, 480.0f);
        for (int i = 0; i < 8; ++i) seed134(39, 320.0f + i * 35.0f, 1040.0f);
    }
    if (pinit(134, &cb) != 0) { std::printf("init134 failed\n"); return 1; }
    SInitEvent initEvent134{134, &cb, false};
    pevent(134, EVENT_INIT, &initEvent134);
    runFrames(134, 1200);
    pevent(134, EVENT_RELEASE, &rel);
    prelease(134);
    int advFus134 = 0;
    for (const auto& kv : g.units) if (kv.second.def == 68) advFus134++;
    bool ok134 = g.badCommands == 0 && g.buildOrdersByDef[68] == 0 &&
                 advFus134 == 0;
    std::printf("afus-buildpower-gate scenario: advFus=%d orders=%d bad=%d\n",
                advFus134, g.buildOrdersByDef[68], g.badCommands);
    ok = ok && ok134;

    // Scenario 135: CPU guardrails. A deliberately slow callback pushes the
    // active AI tick over the hard budget; guard telemetry and adaptive limits
    // must engage without corrupting commands.
    g = World{};
    setupDefs();
    g.mapW = 5200.0f; g.mapH = 4200.0f;
    g.metalIncome = 80.0f; g.energyIncome = 300.0f;
    g.units[10] = {10, 1, 200.0f, 50.0f, 200.0f, false, -1, 1000.0f, 1000.0f};
    g.slowTickDelayMs = 25;
    if (pinit(135, &cb) != 0) { std::printf("init135 failed\n"); return 1; }
    SInitEvent initEvent135{135, &cb, false};
    pevent(135, EVENT_INIT, &initEvent135);
    runFrames(135, 180);
    pevent(135, EVENT_RELEASE, &rel);
    prelease(135);
    bool guardLog135 = g.logText.find("cpu guard:") != std::string::npos;
    bool guardMetrics135 = g.logText.find("placeCap=") != std::string::npos &&
                           g.logText.find("builderCap=") != std::string::npos &&
                           g.logText.find("cpuGuard=") != std::string::npos;
    bool ok135 = g.badCommands == 0 && guardLog135 && guardMetrics135;
    std::printf("cpu-guard scenario: log=%d metrics=%d bad=%d\n",
                int(guardLog135), int(guardMetrics135), g.badCommands);
    ok = ok && ok135;

    if (g.unsnappedOrders != 0) { ok = false; std::printf("unsnapped build commands in final scenario=%d\n", g.unsnappedOrders); }
    std::printf("%s\n", ok ? "MOCK TEST PASS" : "MOCK TEST FAIL");
    return ok ? 0 : 1;
}
