// KorgAI — a small, self-contained skirmish AI for Beyond All Reason.
//
// This file is intentionally standalone: it talks to the Recoil engine only
// through the public C AI callback interface. It has no dependency on other
// AI implementations.
//
// License: GPL-2.0-or-later (the vendored Recoil AI interface headers are GPL).

#include "ExternalAI/Interface/AISCommands.h"
#include "ExternalAI/Interface/AISEvents.h"
#include "ExternalAI/Interface/SSkirmishAICallback.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "korgai_catalog.h"
#include "korgai_placement.h"
#include "korgai_economy.h"
#include "korgai_production.h"
#include "korgai_defense.h"
#include "korgai_military.h"
#include "korgai_grid.h"
#include "korgai_market.h"
#include "korgai_perf.h"
#include "korgai_planner.h"

#ifdef _WIN32
#define KORGAI_EXPORT extern "C" __declspec(dllexport)
#else
#define KORGAI_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace korgai {

static constexpr float PI = 3.14159265358979323846f;
static constexpr int UNIT_BUFFER = 8192;
static constexpr int TICK_FRAMES = 30;          // one decision tick per second
static constexpr int KORG_CMD_GUARD = 25;       // Recoil CMD_GUARD
static constexpr int KORG_CMD_REPAIR = 40;      // Recoil CMD_REPAIR
static constexpr int MAX_PENDING_AGE = 3600;    // give up on a stalled task after 2 min
static constexpr float MAX_METAL_SPOT_DIST = 20000.0f;
static constexpr const char* KORGAI_VERSION = "0.10.3";

class KorgAI {
public:
    int aiId = -1;
    const SSkirmishAICallback* cb = nullptr;

    bool ready = false;
    bool discovered = false;
    bool greeted = false;
    bool homeSet = false;
    bool attacking = false;
    bool rosterLogged0 = false;
    bool rosterLogged360 = false;
    int frame = 0;

    int team = -1;
    int metalId = -1;
    int energyId = -1;
    float mapW = 0.0f, mapH = 0.0f;
    float home[3] = {0.0f, 0.0f, 0.0f};
    bool hasWaterNear = false;
    bool waterScanned = false;
    int waterScanAttempts = 0;
    float waterPoint[2] = {0.0f, 0.0f};
    std::unordered_map<int, int> lastNukeLaunchFrame;
    std::unordered_map<int, int> recentFeatureOrders;
    std::unordered_map<int, int> failedSiteReclaimFrame;
    struct FeatureScanCacheEntry {
        float x = 0.0f, z = 0.0f, radius = 0.0f;
        int frame = -1;
        std::vector<int> ids;
    };
    std::vector<FeatureScanCacheEntry> featureScanCache;
    struct FeatureMetaCacheEntry {
        int defId = -1;
        int resurrectDef = -1;
        bool reclaimable = false;
        float metal = 0.0f;
        float energy = 0.0f;
        float reclaimLeft = 1.0f;
        float x = 0.0f, z = 0.0f;
        int frame = -1000000;
    };
    std::unordered_map<int, FeatureMetaCacheEntry> featureMetaCache;
    static constexpr int FEATURE_SCAN_TTL = 60;
    static constexpr int FEATURE_META_TTL = 150;
    int difficulty = 2; // fixed Superior difficulty (no difficulty option)
    int aggression = 1; // 0=defensive, 1=normal, 2=aggressive
    int factoryChoiceMode = -1; // -1=auto (bot lab first), 0=bots, 1=vehicles
    bool preferVehicleFactory = false;
    float minWind = 0.0f, maxWind = 0.0f, avgWind = 0.0f;
    bool preferWind = false;
    int stagingSinceFrame = -1;
    int statsBuildOrders = 0, statsFightOrders = 0;
    int statsStructureOrders = 0, statsFactoryOrders = 0;
    int statsReclaimOrders = 0, statsRepairOrders = 0, statsGuardOrders = 0;
    int statsMoveOrders = 0, statsStopOrders = 0, statsStockpileOrders = 0, statsLaunchOrders = 0;
    int statsStructureLosses = 0;
    int statsTicks = 0, statsPeakUnits = 0, statsPeakCombat = 0, statsPeakBuilders = 0;
    int statsPeakEnemies = 0, statsPeakEnemyAir = 0;
    double totalTickMs = 0.0, totalTickMaxMs = 0.0;
    int totalTickSamples = 0;
    float enemyBase[3] = {0.0f, 0.0f, 0.0f};
    float rally[3] = {0.0f, 0.0f, 0.0f};

    std::unordered_map<int, DefInfo> defs;
    std::string factionPrefix; // e.g. "arm", "cor", "leg" from our own unit names
    std::vector<int> metalSpots;       // pairs x,z
    std::vector<int> metalSpotsByHome; // indices into metalSpots
    std::vector<int> spotHomeIndex;    // spot index -> home-order index
    bool metalSpotsScanned = false;
    // Coarse land-connectivity grid from home (BFS over terrain height) so
    // land constructors do not waste trips on island spots while still
    // using the land bridge/isthmus paths on connected maps.
    std::vector<unsigned char> landReach;
    int landCols = 0, landRows = 0;
    float landStep = 64.0f;
    int metalSpotAttempts = 0;
    std::vector<Pending> pending;
    std::vector<FailedSite> failedSites;
    std::vector<ActiveBuildingSite> activeBuildSites;

    int mexDef = -1;
    int advMexDef = -1;
    int energyDef = -1;
    int solarDef = -1;
    int windDef = -1;
    int energyStorageDef = -1;
    int metalStorageDef = -1;
    bool t1LabRetired = false;
    mutable std::unordered_map<int, int> unitTeamCache;
    mutable std::unordered_map<int, int> unitDefCache;
    std::unordered_set<int> mexAssistHelperIds;
    int lastMexAssistLogFrame = -100000;
    int heavyPauseStartFrame = -100000;
    int lastBatchPauseLogFrame = -100000;
    int advEnergyDef = -1;
    int fusionDef = -1;
    int advancedFusionDef = -1;
    int factoryDef = -1;
    int advFactoryDef = -1;
    int gantDef = -1;
    int airFactoryDef = -1;
    int advAirFactoryDef = -1;
    int converterDef = -1;
    int advConverterDef = -1;
    int jammerDef = -1;
    int constructorDef = -1;
    int defenseDef = -1;
    int heavyDefenseDef = -1;
    int eliteDefenseDef = -1;
    int aaDef = -1;
    int heavyAADef = -1;
    int eliteAADef = -1;
    int radarDef = -1;
    int advRadarDef = -1;
    int nanoDef = -1;
    int advNanoDef = -1;
    int antinukeDef = -1;
    int nukeDef = -1;
    int lrpcDef = -1;
    int resurrectDef = -1;
    int navalFactoryDef = -1;
    int hoverFactoryDef = -1;
    int hoverCtorDef = -1;
    int shieldDef = -1;
    std::vector<int> combatDefs; // sorted cheap -> expensive

    std::vector<UnitInfo> ownUnits;
    std::vector<EnemyInfo> enemies;
    std::vector<int> commanderUnitIds;
    struct NeutralUnitInfo { int def = -1; float x = 0.0f, z = 0.0f; };
    std::vector<NeutralUnitInfo> neutralUnitsCache;
    bool neutralUnitsCacheValid = false;
    SpatialGrid enemyGrid;
    struct TerrainCacheKey {
        int x = 0, z = 0, radius = 0, relief = 0;
        bool operator==(const TerrainCacheKey& o) const {
            return x == o.x && z == o.z && radius == o.radius && relief == o.relief;
        }
    };
    struct TerrainCacheHash {
        size_t operator()(const TerrainCacheKey& k) const {
            uint64_t h = 1469598103934665603ull;
            auto mix = [&](int v) { h ^= uint32_t(v); h *= 1099511628211ull; };
            mix(k.x); mix(k.z); mix(k.radius); mix(k.relief);
            return size_t(h);
        }
    };
    mutable std::unordered_map<TerrainCacheKey, uint8_t, TerrainCacheHash> openGroundCache;
    mutable int openGroundCacheFrame = -1;
    struct CorridorCacheEntry { float x = 0.0f, z = 0.0f; bool found = false; int frame = -1000000; };
    std::unordered_map<uint64_t, CorridorCacheEntry> corridorCache;
    std::vector<int> corridorParent;
    std::vector<int> corridorQueue;
    std::vector<uint32_t> corridorSeen;
    uint32_t corridorGeneration = 0;
    std::vector<std::pair<float, float>> allyExtractors;
    std::vector<std::pair<float, float>> allyStructures;
    struct AllyStructureInfo {
        int id = -1;
        int defId = -1;
        float x = 0.0f, z = 0.0f;
        bool isDefense = false;
        bool isExtractor = false;
        bool isFactory = false;
        bool isNano = false;
    };
    struct AllyDefenseCluster {
        float x = 0.0f, z = 0.0f;
        int towers = 0;
        int aa = 0;
    };
    std::vector<AllyStructureInfo> allyStructureInfo;
    std::vector<std::pair<float, float>> allyArmyPoints;
    std::vector<AllyDefenseCluster> allyDefenseClusters;
    float frontAnchor[3] = {0.0f, 0.0f, 0.0f}; // x, z, elevation
    bool frontAnchorValid = false;
    int frontAnchorType = 0;
    int frontAnchorFrame = -100000;
    int lastFrontLogFrame = -100000;
    int lastAllyFortifyLogFrame = -100000;
    int lastStatusLogFrame = -100000;
    int attackLaunchCount = 0;
    int raidLaunchCount = 0;
    int localRaidCount = 0;
    int coreEmergencyCount = 0;
    bool coreEmergencyActive = false;
    bool wasAttackingPrevious = false;
    bool wasRaiding = false;
    std::vector<float> ownHeldField;
    std::vector<float> allyHeldField;
    std::vector<std::pair<float, float>> otherTeamExtractors;
    std::vector<std::pair<float, float>> humanStructures;
    int unitBuffer[UNIT_BUFFER];
    int enemyBuffer[UNIT_BUFFER];

    // Decaying spatial threat field (cell size 400 elmos). Enemies contribute
    // their metal value; the field remembers last-seen threats briefly and is
    // used for defensive placement and risky expansion decisions.
    static constexpr float THREAT_CELL = 400.0f;
    int threatW = 0, threatH = 0;
    std::vector<float> threatMap;

    // Scouting/search waypoints (enemy-side base first, then map grid).
    std::vector<std::pair<float, float>> scoutPoints;
    size_t scoutIdx = 0;
    int scoutTargetFrame = -1;
    int lastEnemySeenFrame = -100000;

    int producedCounter = 0;
    int t1LandOrderIndex = 0;
    int t2LandOrderIndex = 0;
    int airOrderIndex = 0;
    int openingBuildLogCount = 0;
    int factoryOrderLogCount = 0;
    bool openingPlanLoggedDone = false;
    std::unordered_set<int> openingPlanSkipped;
    std::unordered_set<int> openingPlanDone;
    // v0.6.43 market/economy scaling state: incumbent job memory, energy
    // free-flow EMA (with in-flight accounting), and map-share expansion
    // pressure estimated from visible/remembered enemy extractors.
    std::unordered_map<int, int> builderLastJobKind;
    std::unordered_map<int, int> builderLastJobFrame;
    float freeEnergyEma = 0.0f;
    float energyDemandEma = 0.0f;
    bool energyEmaInit = false;
    float mapSharePressure = 1.0f;
    int mapShareOwnMex = 0;
    int mapShareEnemyMexSeen = 0;
    int lastMapShareLogFrame = -100000;
    int lastMarketSummaryLogFrame = -100000;
    // v0.6.44: remembered mobile enemy groups, calibrated fight model and
    // per-def combat track record (public callbacks only).
    struct MobileMemory {
        int id = -1;
        int defId = -1;
        float x = 0.0f, z = 0.0f;
        float power = 10.0f;
        int frame = 0;
        bool isAir = false;
        bool isEconomy = false;
        bool isConstructor = false;
        bool isExtractor = false;
        UnitRole role = UnitRole::Other;
        float vx = 0.0f, vz = 0.0f;
        float lastVisibleFrame = -100000;
    };
    std::vector<MobileMemory> enemyMobileMemory;
    float calibratedCombatScale = 1.0f;
    std::unordered_map<int, int> prevCombatDef;
    std::unordered_map<int, float> unitCombatExposure;
    std::unordered_map<int, float> unitCombatLoss;
    std::unordered_map<int, int> squadState; // squad id -> Forming/Moving/Engaged/FallingBack/Regrouping
    std::unordered_map<int, int> squadStateSince;
    std::unordered_set<int> squadFallingBack;
    int lastSquadStateLogFrame = -100000;
    int lastAirWingLogFrame = -100000;
    int lastT2ValueLogFrame = -100000;
    int lastIntelLogFrame = -100000;
    int lastUnitTrackLogFrame = -100000;
    int lastBuildCalibLogFrame = -100000;
    std::unordered_map<int, float> measuredBuildSec;
    // v0.6.46 expansion ledger and site/crew diagnostics.
    std::vector<float> spotHeat;
    std::vector<int> spotLostFrame;
    int lastExpansionLedgerLogFrame = -100000;
    int lastPriceContextLogFrame = -100000;
    int sitesAdoptedCount = 0;
    int sitesPeeledCount = 0;
    int sitesCreatedCount = 0;
    int sitesDedupeCount = 0;
    int sitesContestedCount = 0;
    int lastSiteLogFrame = -100000;
    int lastExpansionPickLogFrame = -100000;
    int lastEnergyMarketLogFrame = -100000;
    std::vector<FactorySentOrder> sentFactoryOrders;
    int lastFactoryQueueLogFrame = -100000;
    int lastSquadAssessLogFrame = -100000;
    int lastDefensePlanLogFrame = -100000;
    float lastDefenseShare = 0.0f;
    float lastDefenseProtected = 0.0f;
    int airWingState = 0; // 0 idle, 1 holding/forming, 2 striking, 3 returning/abort
    int lastAirPlantLogFrame = -100000;
    std::vector<int> scoutPointVisitedFrame;
    mutable int spotClaimCacheFrame = -1;
    mutable std::vector<uint8_t> spotClaimedTick;
    std::vector<int8_t> spotBuildMemo;
    std::vector<int8_t> spotLandMemo;
    mutable long long spotClaimRebuilds = 0;
    mutable long long spotClaimHits = 0;
    long long spotMemoHits = 0;
    // Per-tick work budget for expensive placement searches. Crowded late-game
    // bases can otherwise trigger hundreds of failed ring scans in one second.
    // The runtime limits below shrink automatically when recent ticks are slow.
    static constexpr int PLACEMENT_CELLS_PER_TICK_MAX = 6000;
    static constexpr int PLACEMENT_CELLS_PER_BUILDER_MAX = 2500;
    int placementCellsPerTickLimit = PLACEMENT_CELLS_PER_TICK_MAX;
    int placementCellsPerBuilderLimit = PLACEMENT_CELLS_PER_BUILDER_MAX;
    int placementCellsThisTick = 0;
    int placementBudgetBuilder = -1;
    int placementCellsThisBuilder = 0;
    int activeBuilderId = -1;
    static constexpr int BUILDER_BATCH_MAX = 16;
    int builderBatchLimit = BUILDER_BATCH_MAX;
    // Wall-clock guardrails: hard caps stop expensive placement/builder work
    // within a tick and adapt future budgets based on a smoothed tick time.
    static constexpr double CPU_TICK_SOFT_MS = 12.0;
    static constexpr double CPU_TICK_HARD_MS = 25.0;
    static constexpr double CPU_BUILDER_STOP_MS = 18.0;
    std::chrono::steady_clock::time_point tickStartTime{};
    bool tickTimerActive = false;
    double tickMsEma = 0.0;
    bool tickMsEmaInit = false;
    long long cpuGuardEvents = 0;
    int lastCpuGuardLogFrame = -100000;
    struct PlacementFailKey {
        int defId = -1;
        int cx = 0, cz = 0;
        int clearance = 0, startR = 0, maxR = 0, step = 0, arc = 0;
        bool operator==(const PlacementFailKey& o) const {
            return defId == o.defId && cx == o.cx && cz == o.cz &&
                   clearance == o.clearance && startR == o.startR &&
                   maxR == o.maxR && step == o.step && arc == o.arc;
        }
    };
    struct PlacementFailHash {
        size_t operator()(const PlacementFailKey& k) const {
            uint64_t h = 1469598103934665603ull;
            auto mix = [&](int v) {
                h ^= uint32_t(v);
                h *= 1099511628211ull;
            };
            mix(k.defId); mix(k.cx); mix(k.cz); mix(k.clearance);
            mix(k.startR); mix(k.maxR); mix(k.step); mix(k.arc);
            return size_t(h);
        }
    };
    std::unordered_map<PlacementFailKey, int, PlacementFailHash> placementFailCache;
    static constexpr int PLACEMENT_FAIL_TTL = 180;

    static int quantPlacement(float v, float scale) {
        return int(std::lround(v * scale));
    }

    bool placementFailedRecently(const PlacementFailKey& k) {
        auto it = placementFailCache.find(k);
        if (it == placementFailCache.end()) return false;
        if (frame - it->second < PLACEMENT_FAIL_TTL) return true;
        placementFailCache.erase(it);
        return false;
    }

    void notePlacementFailure(const PlacementFailKey& k) {
        if (placementFailCache.size() > 1024) {
            for (auto it = placementFailCache.begin(); it != placementFailCache.end();) {
                if (frame - it->second >= PLACEMENT_FAIL_TTL)
                    it = placementFailCache.erase(it);
                else ++it;
            }
            if (placementFailCache.size() > 1024) placementFailCache.clear();
        }
        placementFailCache[k] = frame;
    }

    double tickElapsedMs() const {
        if (!tickTimerActive) return 0.0;
        return std::chrono::duration<double, std::milli>(
                   std::chrono::steady_clock::now() - tickStartTime).count();
    }

    void noteCpuGuard(const char* reason, double elapsedMs = -1.0) {
        cpuGuardEvents++;
        if (frame - lastCpuGuardLogFrame < 300) return;
        lastCpuGuardLogFrame = frame;
        if (elapsedMs < 0.0) elapsedMs = tickElapsedMs();
        char buf[220];
        std::snprintf(buf, sizeof(buf),
                      "cpu guard: %s elapsed=%.1fms ema=%.1fms builderCap=%d placeCap=%d events=%lld",
                      reason, elapsedMs, tickMsEma, builderBatchLimit,
                      placementCellsPerTickLimit, cpuGuardEvents);
        log(buf);
    }

    void updateCpuGuardMetrics() {
        if (!tickTimerActive) return;
        double ms = tickElapsedMs();
        if (!tickMsEmaInit) {
            tickMsEma = ms;
            tickMsEmaInit = true;
        } else {
            tickMsEma = tickMsEma * 0.75 + ms * 0.25;
        }
        int newBuilderLimit = BUILDER_BATCH_MAX;
        int newTickLimit = PLACEMENT_CELLS_PER_TICK_MAX;
        int newBuilderCellLimit = PLACEMENT_CELLS_PER_BUILDER_MAX;
        if (tickMsEma > 30.0) {
            newBuilderLimit = 4;
            newTickLimit = 1500;
            newBuilderCellLimit = 600;
        } else if (tickMsEma > 22.0) {
            newBuilderLimit = 6;
            newTickLimit = 2400;
            newBuilderCellLimit = 900;
        } else if (tickMsEma > 15.0) {
            newBuilderLimit = 10;
            newTickLimit = 4000;
            newBuilderCellLimit = 1500;
        }
        builderBatchLimit = newBuilderLimit;
        placementCellsPerTickLimit = newTickLimit;
        placementCellsPerBuilderLimit = newBuilderCellLimit;
        if (ms > CPU_TICK_HARD_MS || tickMsEma > CPU_TICK_SOFT_MS)
            noteCpuGuard("tick over budget", ms);
        tickTimerActive = false;
    }
    int lastPerfLogFrame = -100000;
    int lastScoutPickLogFrame = -100000;
    std::unordered_map<int, float> squadAssessRatio;
    int focusDoseSkips = 0;
    int lastFactoryFloorLogFrame = -100000;
    int sentOrdersRetiredCount = 0;
    bool isPendingSentOrder(int defId, int factoryId) const {
        for (const FactorySentOrder& o : sentFactoryOrders)
            if (o.defId == defId && o.factoryId == factoryId) return true;
        return false;
    }
    int countSentOrders(int defId) const {
        int c = 0;
        for (const FactorySentOrder& o : sentFactoryOrders)
            if (defId < 0 || o.defId == defId) c++;
        return c;
    }
    float lastEnergyPrice = 0.0143f;
    float lastDisplacedRate = 0.0f;
    std::vector<float> coverMap; // field: own static/radar coverage strength per cell
    int lastFieldsLogFrame = -100000;
    int lastEnemyEconLogFrame = -100000;
    int lastStrategyLogFrame = -100000;
    int openingStallIndex = -1;
    int openingStallFrame = 0;
    int openingStallCount = 0;
    float enemyRoleMemory[16] = {0.0f};
    struct LostStructure { int defId = -1; float x = 0.0f, z = 0.0f; int frame = 0; };
    struct TrackedBuilding { int defId = -1; float x = 0.0f, z = 0.0f; };
    std::vector<LostStructure> lostStructures;
    std::unordered_map<int, TrackedBuilding> trackedBuildings;
    std::unordered_map<int, int> selfReclaimedBuildings;
    int lastFightEstimateLogFrame = -100000;
    int lastOpeningEmergencyLogFrame = -100000;
    int lastDefendMode = 0;
    int lastDefendLogFrame = -100000;
    int airAbortUntilFrame = -1;
    int lastAirHoldLogFrame = -100000;
    int lastAirLossLogFrame = -100000;
    std::unordered_set<int> prevAirIds;
    std::unordered_map<int, int> builderFleeUntil;
    std::unordered_map<int, int> factoryStopAt;
    int lastFactoryStopLogFrame = -100000;
    int lastBuilderRetreatLogFrame = -100000;
    struct VisionMapCache {
        int w = 0, h = 0, mip = 0;
        std::vector<int> values;
        bool valid = false;
    };
    VisionMapCache losMapCache, radarMapCache;
    int lastVisionMapFrame = -100000;
    struct EnemyStructureMemory {
        int id = -1;
        int defId = -1;
        float x = 0.0f, z = 0.0f;
        int frame = 0;
        bool radarOnly = false;
    };
    std::vector<EnemyStructureMemory> enemyStructureMemory;
    struct AttackOrigin { float x = 0.0f, z = 0.0f; float weight = 1.0f; int frame = 0; };
    std::vector<AttackOrigin> attackOrigins;
    int lastScoutMemoryLogFrame = -100000;
    int lastRaidMemoryLogFrame = -100000;
    int crewJoinLogCount = 0;
    int lastEscortLogFrame = -100000;
    std::unordered_map<int, int> builderEscorts;
    // Persistent fighting groups: combat units are assigned to small squads
    // and squads receive distinct flank anchors around the engagement point
    // so an army fights as several clusters instead of one dense blob.
    std::unordered_map<int, int> squadByUnit;
    std::unordered_map<int, int> squadIndexByUnit;
    int nextSquadId = 1;
    int squadCountActive = 0;
    float fightRetreatRatio = 1.80f;
    std::unordered_map<int, float> prevOwnCombatHealth;
    std::unordered_map<int, float> prevEnemyLosHealth;
    float ledgerOwnLost = 0.0f, ledgerEnemyLost = 0.0f;
    int ledgerFrames = 0, ledgerQuietFrames = 0;
    bool ledgerActive = false;
    int lastFightLedgerLogFrame = -100000;
    int lastArmyRoleLogFrame = -100000;
    int lastProductionTargetLogFrame = -100000;
    int lastDefenseLaneLogFrame = -100000;
    int lastAirInterceptLogFrame = -100000;
    int lastStrategicTargetLogFrame = -100000;
    int lastShieldLogFrame = -100000;
    int lastDefenseTierLogFrame = -100000;
    int lastAllyDefenseLogFrame = -100000;
    int lastNavalLogFrame = -100000;
    int lastAntinukeLogFrame = -100000;
    int lastAirRetreatLogFrame = -100000;
    int lastRaidChoiceLogFrame = -100000;
    int lastAirTargetLogFrame = -100000;
    int raidGoalFrame = -100000;
    float raidGoalX = 0.0f, raidGoalY = 0.0f, raidGoalZ = 0.0f;
    int raidGoalId = -1;
    int raidGoalDef = -1;
    bool raidGoalValid = false;
    int lastMassingLogFrame = -100000;
    float enemyPeakCombatPower = 0.0f;
    int enemyPeakCombatFrame = -100000;
    int outmassedHoldStartFrame = -1;
    int lossCautionUntilFrame = 0;
    int lastRetreatLogFrame = -100000;
    int lastReconScoutFrame = -100000;
    int reconScoutUntilFrame = 0;
    float reconScoutX = 0.0f, reconScoutZ = 0.0f;
    std::vector<int> metalSpotReconFrame;
    int lastCoastalLogFrame = -100000;
    int lastLrpcTargetLogFrame = -100000;
    int lastRepairPriorityLogFrame = -100000;
    int lastStrategicDeferLogFrame = -100000;
    int lastNanoRepairLogFrame = -100000;
    int lastFieldReclaimLogFrame = -100000;
    int lastResurrectLogFrame = -100000;
    int lastAntinukeReserveLogFrame = -100000;
    int lastNavalBuildLogFrame = -100000;
    int lastAirBuildLogFrame = -100000;
    int lastObsoleteReclaimLogFrame = -100000;
    int lastOuterTowerLogFrame = -100000;
    int lastMexUpgradeLogFrame = -100000;
    std::unordered_map<int, int> armyRoleByUnit;
    int taskRotation = 0;
    int supportRotation = 0;
    enum class WorkerRole { Support, Extractor, Power, Converter };
    std::unordered_map<int, WorkerRole> workerRoles;
    unsigned int workerRoleCounter = 0;
    unsigned int advWorkerRoleCounter = 0;
    unsigned int builderSliceCursor = 0;
    int raidCount = 0;
    int lastChatFrame = -10000;
    int lastEnergyFailFrame = -100000;
    int lastFailDiagFrame = -100000;
    int strategicRetryFrame = -1;
    int lastFailReclaimScanFrame = -100000;
    int lastStuckLogFrame = -100000;
    struct StuckUnitInfo { float x = 0.0f, z = 0.0f; int stationaryTicks = 0; };
    std::unordered_map<int, StuckUnitInfo> stuckUnits;
    bool t2OrderLogged = false;
    bool t2CompleteLogged = false;
    int regroupUntilFrame = 0;
    int retreatOrderFrame = -1;
    int lastLrpcFocusFrame = -100000;
    std::unordered_set<int> waveCommitted;
    std::unordered_set<int> homeGuardIds;
    std::unordered_map<int, int> obsoleteReclaimAt;
    SpatialGrid ownUnitGrid;
    mutable std::vector<int> gridScratch;
    PerfSlices perfSlices;
    DecisionCounters decisions;
    SpendProfile spendProfile;
    float baseAxisX = 1.0f, baseAxisZ = 0.0f;
    float streetHalfWidth = 32.0f;
    float streetReach = 2400.0f;
    bool streetLogged = false;
    int strategyMode = 0;
    bool enemyTechSeen = false;
    bool enemyEcoHeavy = false;
    bool enemyTurtle = false;
    int latticeFlushCount = 0, latticeApartCount = 0, latticeIsleCount = 0;
    double perfSumMs = 0.0, perfMaxMs = 0.0;
    int perfSamples = 0;
    int perfSliceSamples = 0;
    bool openingComplete = false;
    int issuedLogs = 0;
    int nukeMassSinceFrame = -1;

    void log(const std::string& msg) const {
        if (cb && cb->Log_log) {
            std::string line = "KorgAI: " + msg;
            cb->Log_log(aiId, line.c_str());
        }
    }

    std::string defName(int defId) const {
        auto it = defs.find(defId);
        return (it == defs.end()) ? std::string("?") : it->second.name;
    }

    // Recoil's CGameHelper::Pos2BuildPos snaps command positions to a 16-elmo
    // grid (BUILD_SQUARE_SIZE) using SQUARE_SIZE=8. BAR's Lua gadgets compare
    // command positions against the snapped unit position, so send the same
    // snapped position the engine will build at.
    static float snapBuildCoord(float v, int size) {
        if (size & 2) return std::floor(v / 16.0f) * 16.0f + 8.0f;
        return std::floor((v + 8.0f) / 16.0f) * 16.0f;
    }
    void snapBuildPos(int defId, float& x, float& z) const {
        auto it = defs.find(defId);
        if (it == defs.end()) return;
        x = snapBuildCoord(x, it->second.xsize);
        z = snapBuildCoord(z, it->second.zsize);
    }

    // Unit_getPos() in the Recoil callback returns the model midpoint
    // (midPos), not the building/base position that Lua's
    // Spring.GetUnitPosition() and build commands use. Models whose origin is
    // off-centre (e.g. Cortex cormex/cormoho) therefore report a shifted
    // position. Recover the canonical base position of an extractor from the
    // metal spot it belongs to.
    bool extractorBasePos(int defId, float mx, float mz, float& outX, float& outZ) const {
        if (metalSpots.empty()) return false;
        float bestD = 1e30f;
        int best = -1;
        if (!metalSpotsByHome.empty()) {
            for (int idx : metalSpotsByHome) {
                float d = dist2D(mx, mz, spotX(idx), spotZ(idx));
                if (d < bestD) { bestD = d; best = idx; }
            }
        } else {
            for (int idx = 0; idx < int(metalSpots.size() / 2); ++idx) {
                float d = dist2D(mx, mz, spotX(idx), spotZ(idx));
                if (d < bestD) { bestD = d; best = idx; }
            }
        }
        if (best < 0 || bestD > 200.0f) return false;
        float x = spotX(best), z = spotZ(best);
        snapBuildPos(defId, x, z);
        outX = x; outZ = z;
        return true;
    }

    bool isWaterOnlyDef(int defId) const {
        auto it = defs.find(defId);
        return it != defs.end() && it->second.isWaterOnly;
    }

    bool isBaseBuilderDef(int defId) const {
        auto it = defs.find(defId);
        return it != defs.end() && it->second.isBaseBuilder;
    }

    bool isAssistDroneDef(int defId) const {
        auto it = defs.find(defId);
        return it != defs.end() && it->second.isAssistDrone;
    }

    bool isCommanderDef(int defId) const {
        auto it = defs.find(defId);
        return it != defs.end() && it->second.isCommander;
    }

    bool isManufacturingDef(int defId) const {
        if (defId < 0) return false;
        return defId == factoryDef || defId == advFactoryDef || defId == gantDef ||
               defId == airFactoryDef || defId == advAirFactoryDef || defId == navalFactoryDef ||
               defId == hoverFactoryDef;
    }

    bool isLargeBuildingDef(int defId) const {
        return isManufacturingDef(defId) ||
               defId == nukeDef || defId == fusionDef ||
               defId == advancedFusionDef || defId == lrpcDef;
    }

    // Ground-unit hull width available to us (owned mobile ground units plus
    // ground units our plants can make). Shared walkways/aisles are sized from
    // this rather than from turret footprints so the largest fielded unit can
    // actually walk through the base.
    float widestGroundHull() const {
        float widest = 0.0f;
        auto consider = [&](int defId) {
            auto it = defs.find(defId);
            if (it == defs.end()) return;
            const DefInfo& d = it->second;
            if (!sameFaction(d) || d.isAir || d.speed <= 1.0f) return;
            if (d.minWaterDepth > 0.5f) return;
            float side = float(std::max(d.xsize, d.zsize)) * 8.0f;
            if (side > widest) widest = side;
        };
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            if (!u.isMobileBuilder && !u.isCombat) continue;
            consider(u.def);
        }
        for (const UnitInfo& f : ownUnits) {
            if (!f.isFactory || f.beingBuilt) continue;
            if (f.def == airFactoryDef || f.def == advAirFactoryDef) continue;
            auto dit = defs.find(f.def);
            if (dit == defs.end()) continue;
            for (int opt : dit->second.buildOptions) consider(opt);
        }
        return widest;
    }

    void updateStreetGeometry() {
        float hull = widestGroundHull();
        float laneWidth = std::clamp(hull * 2.0f, 64.0f, 320.0f);
        streetHalfWidth = laneWidth * 0.5f;
        streetReach = std::clamp(std::min(mapW, mapH) * 0.35f, 1600.0f, 4200.0f);
    }

    // Reserved crossing walkways on both axes, phased from the map corner so
    // allied bases share the same street lines (centers at 360 + 720*k). Base
    // streets stay clear of buildings across the base/approach region and are
    // wide enough for the widest fielded ground hull on cramped maps.
    bool inReservedStreet(float x, float z, float radius) const {
        if (mapW <= 0.0f || mapH <= 0.0f) return false;
        if (dist2D(x, z, home[0], home[2]) > streetReach + radius) return false;
        const float pitch = 720.0f;
        const float phase = 360.0f;
        auto laneDistance = [&](float v) {
            float k = std::floor((v - phase) / pitch + 0.5f);
            float center = phase + k * pitch;
            return std::fabs(v - center);
        };
        if (laneDistance(x) < streetHalfWidth + radius) return true;
        if (laneDistance(z) < streetHalfWidth + radius) return true;
        return false;
    }

    bool heavyPowerBandPoint(float back, float& ox, float& oz) const {
        float ax = home[0], az = home[2];
        factoryClusterAnchor(ax, az);
        float fx = baseAxisX, fz = baseAxisZ;
        if (std::fabs(fx) + std::fabs(fz) < 0.5f) { fx = 1.0f; fz = 0.0f; }
        float rx = ax - fx * back;
        float rz = az - fz * back;
        const float margin = 360.0f;
        if (rx < margin || rz < margin || rx > mapW - margin || rz > mapH - margin)
            return false;
        if (dist2D(rx, rz, home[0], home[2]) < back * 0.5f) return false;
        ox = rx; oz = rz;
        return true;
    }

    bool anyBuilderCanBuild(int defId) const {
        if (defId < 0 || !cb) return false;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isMobileBuilder || u.beingBuilt || u.stunned) continue;
            if (canBuilderBuild(u.def, defId)) return true;
        }
        return false;
    }

    // Reserved clear ring around factories/gantries/shipyards so produced units
    // can leave the building without a turret/solar/structure blocking the exit.
    float manufacturingKeepout(int defId) const {
        auto it = defs.find(defId);
        if (it == defs.end()) return 220.0f;
        float side = float(std::max(it->second.xsize, it->second.zsize)) * 8.0f;
        return std::max(190.0f, side * 0.5f + 180.0f);
    }

    bool isCombatDefense(const UnitInfo& u) const {
        if (!u.isDefense) return false;
        if (u.def == antinukeDef || u.def == nukeDef || u.def == lrpcDef) return false;
        return true;
    }

    bool isRealConstructorDef(int defId) const {
        auto it = defs.find(defId);
        if (it == defs.end()) return false;
        const DefInfo& d = it->second;
        if (!d.isBuilder || d.speed <= 1.0f) return false;
        const std::string& ln = d.lowerName;
        if (contains(ln, "com") || contains(ln, "assistdrone") || contains(ln, "assistvehicle") ||
            contains(ln, "respawn") || contains(ln, "basebuilder") || contains(ln, "effigy"))
            return false;
        if (resurrectDef >= 0 && defId == resurrectDef) return false;
        if (d.buildOptionsKnown && d.buildOptions.empty()) return false;
        // Minesweepers/very specialised builders (e.g. Arm armmlv) are
        // technically builders with a few mine options; they must not inflate
        // the constructor target or be treated as general constructors.
        for (int id : {mexDef, advMexDef, energyDef, advEnergyDef, factoryDef,
                       advFactoryDef, gantDef, radarDef, defenseDef, nanoDef,
                       fusionDef, advancedFusionDef, converterDef, shieldDef,
                       antinukeDef, nukeDef, lrpcDef}) {
            if (id < 0) continue;
            if (std::find(d.buildOptions.begin(), d.buildOptions.end(), id) != d.buildOptions.end())
                return true;
        }
        return false;
    }

    bool isConstructionUnit(const UnitInfo& u) const {
        return u.isConstructor;
    }

    bool init(const SSkirmishAICallback* callback) {
        cb = callback;
        if (!cb) return false;

        team = cb->Game_getMyTeam
                   ? cb->Game_getMyTeam(aiId)
                   : (cb->SkirmishAI_getTeamId ? cb->SkirmishAI_getTeamId(aiId) : 0);
        if (team < 0) team = 0;
        metalId = cb->getResourceByName ? cb->getResourceByName(aiId, "Metal") : -1;
        energyId = cb->getResourceByName ? cb->getResourceByName(aiId, "Energy") : -1;

        int sqW = cb->Map_getWidth ? cb->Map_getWidth(aiId) : 0;
        int sqZ = cb->Map_getHeight ? cb->Map_getHeight(aiId) : 0;
        mapW = float(sqW) * 8.0f;
        mapH = float(sqZ) * 8.0f;
        if (cb->Map_getMinWind) minWind = cb->Map_getMinWind(aiId);
        if (cb->Map_getMaxWind) maxWind = cb->Map_getMaxWind(aiId);
        avgWind = (minWind + maxWind) * 0.5f;

        // Optional lobby AI options (data/AIOptions.lua). Difficulty is fixed
        // to Superior; stale difficulty option values from old configs are ignored.
        if (cb->SkirmishAI_OptionValues_getValueByKey) {
            const char* a = cb->SkirmishAI_OptionValues_getValueByKey(aiId, "aggression");
            if (a) {
                std::string av = lower(a);
                if (av == "defensive" || av == "0") aggression = 0;
                else if (av == "aggressive" || av == "2") aggression = 2;
                else aggression = 1;
            }
            const char* ft = cb->SkirmishAI_OptionValues_getValueByKey(aiId, "factorytype");
            if (ft) {
                std::string fts = lower(ft);
                if (fts == "bots" || fts == "bot" || fts == "0") factoryChoiceMode = 0;
                else if (fts == "vehicles" || fts == "vehicle" || fts == "1") factoryChoiceMode = 1;
                else factoryChoiceMode = -1;
            }
        }
        // Do NOT read Map_getStartPos here: at AI init it can still be the team
        // default (0,0,0), which made both bots think their base was the map
        // corner and walk to the same build spot. The real base is taken from
        // our first spawned unit on the first update (see discoverDefs).
        ready = true;
        {
            std::string msg = "initialized options difficulty=superior aggression=" +
                std::string(aggression == 0 ? "defensive" : (aggression == 2 ? "aggressive" : "normal")) +
                " factorytype=" +
                std::string(factoryChoiceMode < 0 ? "auto" : (factoryChoiceMode == 1 ? "vehicles" : "bots")) +
                " wind=" + std::to_string(int(std::lround(minWind))) + "-" +
                std::to_string(int(std::lround(maxWind))) + " avg=" +
                std::to_string(int(std::lround(avgWind)));
            log(msg);
        }
        return true;
    }

    void sendChat(const std::string& text) {
        if (!cb || !cb->Engine_handleCommand) return;
        SSendTextMessageCommand cmd{};
        cmd.text = text.c_str();
        cmd.zone = 0;
        cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1, COMMAND_SEND_TEXT_MESSAGE, &cmd);
    }

    static std::string lower(const std::string& s) {
        std::string out = s;
        for (char& c : out) {
            if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        }
        return out;
    }

    static bool contains(const std::string& s, const char* needle) {
        return s.find(needle) != std::string::npos;
    }

    bool sameFaction(const DefInfo& d) const {
        if (factionPrefix.empty()) return true;
        return d.lowerName.rfind(factionPrefix, 0) == 0;
    }

    // Single fixed Superior difficulty: decisions use a 1.30x effective income
    // estimate (no resource cheats) and commit to pushes slightly earlier.
    float difficultyIncomeMult() const { return 1.30f; }

    // Compact role table used for production mix and threat response, not
    // hard build orders. Unknown factions/units fall back to stat-based roles.
    static UnitRole roleFromName(const std::string& ln) {
        static const std::unordered_map<std::string, UnitRole> roles = {
            // Armada T1/T2 land
            {"armpw", UnitRole::Raider}, {"armflea", UnitRole::Raider},
            {"armrock", UnitRole::Assault}, {"armham", UnitRole::Skirmish},
            {"armwar", UnitRole::Riot}, {"armjeth", UnitRole::AntiAir},
            {"armfast", UnitRole::Raider}, {"armzeus", UnitRole::Assault},
            {"armfboy", UnitRole::Heavy}, {"armmav", UnitRole::Riot},
            {"armfido", UnitRole::Artillery}, {"armspid", UnitRole::Raider},
            {"armsnipe", UnitRole::Artillery}, {"armaak", UnitRole::AntiAir},
            {"armah", UnitRole::AntiAir}, {"armamph", UnitRole::AntiAir},
            {"armfig", UnitRole::AntiAir}, {"armhawk", UnitRole::AntiAir},
            {"armaas", UnitRole::AntiAir}, {"armpt", UnitRole::AntiAir},
            // Air branch: scouts, bombers, gunships and heavier aircraft.
            {"armpeep", UnitRole::Scout}, {"armawac", UnitRole::Scout},
            {"armthund", UnitRole::Bomber}, {"armpnix", UnitRole::Bomber},
            {"armliche", UnitRole::Bomber}, {"armkam", UnitRole::Raider},
            {"armbrawl", UnitRole::Raider}, {"armblade", UnitRole::Heavy},
            {"armstil", UnitRole::Assault}, {"armseap", UnitRole::Bomber},
            {"armsehak", UnitRole::Scout}, {"armsaber", UnitRole::Assault},
            {"armsb", UnitRole::Bomber}, {"armsfig", UnitRole::AntiAir},
            {"armsfig2", UnitRole::AntiAir}, {"armlance", UnitRole::Bomber},
            {"armvader", UnitRole::Raider},
            {"armfav", UnitRole::Raider}, {"armflash", UnitRole::Raider},
            {"armpincer", UnitRole::Raider}, {"armstump", UnitRole::Skirmish},
            {"armart", UnitRole::Artillery}, {"armjanus", UnitRole::Assault},
            {"armsam", UnitRole::AntiAir}, {"armlatnk", UnitRole::Raider},
            {"armgremlin", UnitRole::Raider}, {"armbull", UnitRole::Skirmish},
            {"armmanni", UnitRole::Artillery}, {"armmart", UnitRole::Artillery},
            {"armmerl", UnitRole::Artillery}, {"armyork", UnitRole::AntiAir},
            // Armada static AA
            {"armrl", UnitRole::AntiAir}, {"armferret", UnitRole::AntiAir},
            {"armcir", UnitRole::AntiAir}, {"armflak", UnitRole::AntiAir},
            {"armmercury", UnitRole::AntiAir},
            // Cortex T1/T2 land
            {"corak", UnitRole::Raider}, {"corstorm", UnitRole::Assault},
            {"corthud", UnitRole::Skirmish}, {"corcrash", UnitRole::AntiAir},
            {"cortermite", UnitRole::Raider}, {"corpyro", UnitRole::Raider},
            {"corsumo", UnitRole::Heavy}, {"corcan", UnitRole::Skirmish},
            {"cormort", UnitRole::Artillery}, {"corhrk", UnitRole::Artillery},
            {"coraak", UnitRole::AntiAir}, {"coramph", UnitRole::Raider},
            {"corsok", UnitRole::Skirmish}, {"corshiva", UnitRole::Heavy},
            {"corkarg", UnitRole::Heavy}, {"corcat", UnitRole::Artillery},
            {"corkorg", UnitRole::Heavy}, {"corjugg", UnitRole::Heavy},
            {"corgator", UnitRole::Raider}, {"corraid", UnitRole::Skirmish},
            {"corlevlr", UnitRole::Riot}, {"corwolv", UnitRole::Artillery},
            {"cormist", UnitRole::AntiAir}, {"corseal", UnitRole::Raider},
            {"corparrow", UnitRole::Raider}, {"correap", UnitRole::Skirmish},
            {"corgol", UnitRole::Heavy}, {"cormart", UnitRole::Artillery},
            {"corsent", UnitRole::AntiAir}, {"corvroc", UnitRole::Artillery},
            {"corban", UnitRole::Assault}, {"cortrem", UnitRole::Artillery},
            // Cortex aircraft: fighters are AA, bombers/attackers handle
            // ground targets. Without these, Cortex fighters fell back to
            // generic Raider role and the air factory spammed light scouts.
            {"corfink", UnitRole::Scout}, {"corveng", UnitRole::AntiAir},
            {"corshad", UnitRole::Bomber}, {"corbw", UnitRole::Raider},
            {"corvamp", UnitRole::AntiAir}, {"corape", UnitRole::Bomber},
            {"corhurc", UnitRole::Bomber}, {"cortitan", UnitRole::Bomber},
            {"corcrwh", UnitRole::AntiAir}, {"corawac", UnitRole::Scout},
            {"corseah", UnitRole::Scout}, {"corcut", UnitRole::Assault},
            {"corsb", UnitRole::Bomber}, {"corsfig", UnitRole::AntiAir},
            {"corsfig2", UnitRole::AntiAir}, {"corhunt", UnitRole::Scout},
            {"corseap", UnitRole::Bomber},
            // Legion aircraft.
            {"legfig", UnitRole::AntiAir}, {"legkam", UnitRole::Raider},
            {"legcib", UnitRole::Bomber}, {"legmos", UnitRole::Raider},
            {"leglts", UnitRole::Scout}, {"legstronghold", UnitRole::Assault},
            {"legmineb", UnitRole::Bomber}, {"legatorpbomber", UnitRole::Bomber},
            {"legafigdef", UnitRole::AntiAir}, {"legvenator", UnitRole::AntiAir},
            {"legphoenix", UnitRole::Bomber}, {"legfort", UnitRole::Heavy},
            {"legwhisper", UnitRole::Scout}, {"legionnaire", UnitRole::AntiAir},
            {"legspfighter", UnitRole::AntiAir}, {"legspbomber", UnitRole::Bomber},
            {"legspcarrier", UnitRole::AntiAir},
            {"legspsurfacegunship", UnitRole::Assault},
            {"legsptorpgunship", UnitRole::Bomber},
            {"legspradarsonarplane", UnitRole::Scout},
            // Cortex static AA
            {"corrl", UnitRole::AntiAir}, {"cormadsam", UnitRole::AntiAir},
            {"corflak", UnitRole::AntiAir}, {"corerad", UnitRole::AntiAir},
            {"corscreamer", UnitRole::AntiAir},
        };
        auto it = roles.find(ln);
        return it == roles.end() ? UnitRole::Other : it->second;
    }

    static UnitRole inferRole(const DefInfo& d, const std::string& ln) {
        UnitRole named = roleFromName(ln);
        if (named != UnitRole::Other) return named;
        if (d.isBuilder || !d.canAttack) return UnitRole::Other;
        if (d.antiAirOnly) return UnitRole::AntiAir;
        if (d.weaponRange >= 550.0f) return UnitRole::Artillery;
        if (d.health >= 1800.0f && d.costMetal >= 250.0f) return UnitRole::Heavy;
        if (d.speed >= 70.0f) return UnitRole::Raider;
        if (d.speed <= 35.0f && d.weaponRange < 450.0f) return UnitRole::Riot;
        return UnitRole::Skirmish;
    }

    // getFriendlyUnits() returns the whole ally team, not just our own team.
    // In 2v2/team games we must only control our own team's units.
    int unitTeamOf(int unitId) const {
        if (!cb || !cb->Unit_getTeam) return team;
        auto it = unitTeamCache.find(unitId);
        if (it != unitTeamCache.end()) return it->second;
        int ut = cb->Unit_getTeam(aiId, unitId);
        if (unitTeamCache.size() >= 8192) unitTeamCache.clear();
        unitTeamCache.emplace(unitId, ut);
        return ut;
    }

    int unitDefOf(int unitId) const {
        if (!cb || !cb->Unit_getDef) return -1;
        auto it = unitDefCache.find(unitId);
        if (it != unitDefCache.end()) return it->second;
        int def = cb->Unit_getDef(aiId, unitId);
        if (unitDefCache.size() >= 8192) unitDefCache.clear();
        unitDefCache.emplace(unitId, def);
        return def;
    }

    bool isOwnUnit(int unitId) const {
        if (!cb || !cb->Unit_getTeam) return true;
        return unitTeamOf(unitId) == team;
    }

    bool canBuilderBuild(int builderDef, int targetDef) const {
        auto it = defs.find(builderDef);
        if (it == defs.end()) return false;
        // Only fall back to trying the command if the build-option callback is
        // unavailable. A known-empty list means this unit really cannot build
        // (e.g. resurrection bots, base-builder pads, assist drones).
        if (!it->second.buildOptionsKnown) return true;
        for (int opt : it->second.buildOptions) if (opt == targetDef) return true;
        return false;
    }

    void discoverDefs() {
        if (!cb->getUnitDefs) return;

        // Refresh cached map/static info in case init ran before these were ready.
        if (mapW <= 0.0f || mapH <= 0.0f) {
            int sqW = cb->Map_getWidth ? cb->Map_getWidth(aiId) : 0;
            int sqZ = cb->Map_getHeight ? cb->Map_getHeight(aiId) : 0;
            mapW = float(sqW) * 8.0f;
            mapH = float(sqZ) * 8.0f;
        }
        if (cb->Map_getMinWind) minWind = cb->Map_getMinWind(aiId);
        if (cb->Map_getMaxWind) maxWind = cb->Map_getMaxWind(aiId);
        avgWind = (minWind + maxWind) * 0.5f;
        if (metalId < 0 && cb->getResourceByName) metalId = cb->getResourceByName(aiId, "Metal");
        if (energyId < 0 && cb->getResourceByName) energyId = cb->getResourceByName(aiId, "Energy");

        // Find our real base position and faction from our own units. Prefer
        // the commander in case the engine returns units in an arbitrary order
        // (e.g. modes that spawn extra starting units).
        int ownCount = cb->getFriendlyUnits ? cb->getFriendlyUnits(aiId, unitBuffer, UNIT_BUFFER) : 0;
        ownCount = std::clamp(ownCount, 0, UNIT_BUFFER);
        if (ownCount <= 0) return; // wait for commander/first unit to spawn

        int firstUnitId = -1;
        int commanderId = -1;
        std::string firstUnitName;
        std::string commanderName;
        std::string detectedFaction;
        auto commanderNameOf = [](const std::string& ln) {
            if (ln.empty() || contains(ln, "effigy")) return false;
            if (ln.rfind("armcom", 0) == 0) return true;
            if (ln.rfind("corcom", 0) == 0) return true;
            if (ln.rfind("legcom", 0) == 0) return true;
            return false;
        };
        for (int i = 0; i < ownCount; ++i) {
            int id = unitBuffer[i];
            if (!isOwnUnit(id)) continue;
            int d = unitDefOf(id);
            if (d < 0) continue;
            if (firstUnitId < 0) firstUnitId = id;
            const char* nm = (cb->UnitDef_getName) ? cb->UnitDef_getName(aiId, d) : nullptr;
            std::string ln = nm ? lower(nm) : "";
            if (firstUnitName.empty() && !ln.empty()) firstUnitName = ln;
            if (detectedFaction.empty() && ln.size() >= 3 &&
                (ln.rfind("arm", 0) == 0 || ln.rfind("cor", 0) == 0 || ln.rfind("leg", 0) == 0)) {
                detectedFaction = ln.substr(0, 3);
            }
            if (commanderId < 0 && commanderNameOf(ln)) {
                commanderId = id;
                commanderName = ln;
            }
        }
        int anchorId = (commanderId >= 0) ? commanderId : firstUnitId;
        if (anchorId < 0) return;
        if (cb->Unit_getPos) {
            float pos[3] = {0, 0, 0};
            cb->Unit_getPos(aiId, anchorId, pos);
            home[0] = pos[0]; home[1] = pos[1]; home[2] = pos[2];
            homeSet = true;
            enemyBase[0] = mapW - home[0];
            enemyBase[2] = mapH - home[2];
            enemyBase[1] = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, enemyBase[0], enemyBase[2]) : home[1];

            chooseRallyPoint();
        }
        if (factionPrefix.empty() && !commanderName.empty() && commanderName.size() >= 3 &&
            std::isalpha(static_cast<unsigned char>(commanderName[0])) &&
            std::isalpha(static_cast<unsigned char>(commanderName[1])) &&
            std::isalpha(static_cast<unsigned char>(commanderName[2]))) {
            factionPrefix = commanderName.substr(0, 3);
        }
        if (factionPrefix.empty() && !detectedFaction.empty()) factionPrefix = detectedFaction;
        if (factionPrefix.empty() && firstUnitName.size() >= 3 &&
            std::isalpha(static_cast<unsigned char>(firstUnitName[0])) &&
            std::isalpha(static_cast<unsigned char>(firstUnitName[1])) &&
            std::isalpha(static_cast<unsigned char>(firstUnitName[2]))) {
            factionPrefix = firstUnitName.substr(0, 3);
        }
        if (!homeSet || factionPrefix.empty()) return;

        int n = cb->getUnitDefs(aiId, nullptr, 0);
        if (n <= 0) return;
        n = std::min(n, 100000);
        std::vector<int> ids;
        ids.resize(size_t(n));
        int got = cb->getUnitDefs(aiId, ids.data(), n);
        if (got <= 0) return;
        ids.resize(size_t(std::clamp(got, 0, n)));

        for (int id : ids) {
            if (id < 0) continue;
            DefInfo d;
            d.id = id;
            const char* nm = cb->UnitDef_getName ? cb->UnitDef_getName(aiId, id) : nullptr;
            d.name = nm ? nm : "";
            d.lowerName = lower(d.name);

            if (metalId >= 0 && cb->UnitDef_getCost)
                d.costMetal = cb->UnitDef_getCost(aiId, id, metalId);
            if (energyId >= 0 && cb->UnitDef_getCost)
                d.costEnergy = cb->UnitDef_getCost(aiId, id, energyId);
            d.speed = cb->UnitDef_getSpeed ? cb->UnitDef_getSpeed(aiId, id) : 0.0f;
            d.isBuilder = cb->UnitDef_isBuilder ? cb->UnitDef_isBuilder(aiId, id) : false;
            // UnitDef_isAbleToAttack returns the raw canAttack flag, which defaults
            // true in Recoil even for unarmed buildings. A real weapon range is the
            // reliable "armed" test.
            bool ableToAttack = cb->UnitDef_isAbleToAttack ? cb->UnitDef_isAbleToAttack(aiId, id) : false;
            float maxWeaponRange = cb->UnitDef_getMaxWeaponRange ? cb->UnitDef_getMaxWeaponRange(aiId, id) : 0.0f;
            d.weaponRange = maxWeaponRange;
            d.canAttack = ableToAttack && maxWeaponRange > 0.0f;
            if (d.canAttack && cb->UnitDef_getWeaponMounts &&
                cb->UnitDef_WeaponMount_getOnlyTargetCategory && cb->Game_getCategoryFlag) {
                int vtol = cb->Game_getCategoryFlag(aiId, "VTOL");
                if (vtol != 0) {
                    int mounts = std::clamp(cb->UnitDef_getWeaponMounts(aiId, id), 0, 32);
                    for (int m = 0; m < mounts; ++m) {
                        int only = cb->UnitDef_WeaponMount_getOnlyTargetCategory(aiId, id, m);
                        if (only != 0 && (only & vtol) != 0 && (only & ~vtol) == 0) {
                            d.antiAirOnly = true;
                            break;
                        }
                    }
                }
            }
            if (d.canAttack && cb->UnitDef_getWeaponMounts &&
                cb->UnitDef_WeaponMount_getWeaponDef) {
                int mounts = std::clamp(cb->UnitDef_getWeaponMounts(aiId, id), 0, 32);
                int dmgTypes = cb->WeaponDef_getNumDamageTypes
                                   ? std::clamp(cb->WeaponDef_getNumDamageTypes(aiId), 1, 32) : 0;
                for (int m = 0; m < mounts; ++m) {
                    int wd = cb->UnitDef_WeaponMount_getWeaponDef(aiId, id, m);
                    if (wd < 0) continue;
                    float reload = cb->WeaponDef_getReload
                                       ? cb->WeaponDef_getReload(aiId, wd) : 1.0f;
                    if (reload < 0.05f) reload = 0.05f;
                    int salvo = cb->WeaponDef_getSalvoSize
                                    ? std::max(1, cb->WeaponDef_getSalvoSize(aiId, wd)) : 1;
                    int proj = cb->WeaponDef_getProjectilesPerShot
                                   ? std::max(1, cb->WeaponDef_getProjectilesPerShot(aiId, wd)) : 1;
                    float dmg = 0.0f;
                    if (dmgTypes > 0 && cb->WeaponDef_Damage_getTypes) {
                        float types[32] = {0.0f};
                        int gotTypes = cb->WeaponDef_Damage_getTypes(aiId, wd, types, dmgTypes);
                        gotTypes = std::clamp(gotTypes, 0, 32);
                        float sum = 0.0f; int cnt = 0;
                        for (int k = 0; k < gotTypes; ++k) {
                            if (types[k] > 0.0f) { sum += types[k]; ++cnt; }
                        }
                        if (cnt > 0) dmg = sum / float(cnt);
                    }
                    bool paralyzer = cb->WeaponDef_isParalyzer && cb->WeaponDef_isParalyzer(aiId, wd);
                    if (paralyzer) dmg *= 0.5f;
                    float dps = dmg * float(salvo) * float(proj) / reload;
                    if (d.antiAirOnly) d.aaDps += dps;
                    else d.dps += dps;
                    if (cb->WeaponDef_getAreaOfEffect) {
                        float aoe = cb->WeaponDef_getAreaOfEffect(aiId, wd);
                        if (aoe > d.aoe) d.aoe = aoe;
                    }
                    if (cb->WeaponDef_getRange) {
                        float rng = cb->WeaponDef_getRange(aiId, wd);
                        if (rng > d.weaponRange) d.weaponRange = rng;
                    }
                }
            }
            if (cb->UnitDef_getShieldDef && cb->WeaponDef_isShield &&
                cb->WeaponDef_Shield_getRadius) {
                int sd = cb->UnitDef_getShieldDef(aiId, id);
                if (sd >= 0 && cb->WeaponDef_isShield(aiId, sd)) {
                    float sr = cb->WeaponDef_Shield_getRadius(aiId, sd);
                    if (sr > 1.0f) d.shieldRadius = sr;
                }
            }
            d.health = cb->UnitDef_getHealth ? cb->UnitDef_getHealth(aiId, id) : 0.0f;
            d.buildTime = cb->UnitDef_getBuildTime ? cb->UnitDef_getBuildTime(aiId, id) : 0.0f;
            d.buildSpeed = cb->UnitDef_getBuildSpeed ? cb->UnitDef_getBuildSpeed(aiId, id) : 0.0f;
            d.isAir = cb->UnitDef_isAbleToFly ? cb->UnitDef_isAbleToFly(aiId, id) : false;
            if (metalId >= 0 && cb->UnitDef_getExtractsResource)
                d.extractsMetal = cb->UnitDef_getExtractsResource(aiId, id, metalId);
            if (energyId >= 0 && cb->UnitDef_getResourceMake)
                d.energyMake = cb->UnitDef_getResourceMake(aiId, id, energyId);
            if (energyId >= 0 && cb->UnitDef_getUpkeep)
                d.energyUpkeep = cb->UnitDef_getUpkeep(aiId, id, energyId);
            if (energyId >= 0 && cb->UnitDef_getWindResourceGenerator)
                d.windGen = cb->UnitDef_getWindResourceGenerator(aiId, id, energyId);
            if (metalId >= 0 && cb->UnitDef_getMakesResource)
                d.metalMake = cb->UnitDef_getMakesResource(aiId, id, metalId);
            d.radarRadius = cb->UnitDef_getRadarRadius ? float(cb->UnitDef_getRadarRadius(aiId, id)) : 0.0f;
            d.jammerRadius = cb->UnitDef_getJammerRadius ? float(cb->UnitDef_getJammerRadius(aiId, id)) : 0.0f;
            d.buildDistance = cb->UnitDef_getBuildDistance ? cb->UnitDef_getBuildDistance(aiId, id) : 0.0f;
            d.canAssist = cb->UnitDef_isAbleToAssist ? cb->UnitDef_isAbleToAssist(aiId, id) : false;
            d.minWaterDepth = cb->UnitDef_getMinWaterDepth ? cb->UnitDef_getMinWaterDepth(aiId, id) : 0.0f;
            d.maxWaterDepth = cb->UnitDef_getMaxWaterDepth ? cb->UnitDef_getMaxWaterDepth(aiId, id) : 0.0f;
            d.canResurrect = cb->UnitDef_isAbleToResurrect ? cb->UnitDef_isAbleToResurrect(aiId, id) : false;
            if (cb->UnitDef_getStockpileDef) {
                d.stockpileKnown = true;
                d.stockpileDef = cb->UnitDef_getStockpileDef(aiId, id);
            }
            d.xsize = cb->UnitDef_getXSize ? std::max(1, cb->UnitDef_getXSize(aiId, id)) : 4;
            d.zsize = cb->UnitDef_getZSize ? std::max(1, cb->UnitDef_getZSize(aiId, id)) : 4;

            if (cb->UnitDef_getBuildOptions) {
                d.buildOptionsKnown = true;
                int nb = cb->UnitDef_getBuildOptions(aiId, id, nullptr, 0);
                if (nb > 0) {
                    nb = std::min(nb, 512);
                    d.buildOptions.resize(size_t(nb));
                    int b = cb->UnitDef_getBuildOptions(aiId, id, d.buildOptions.data(), nb);
                    d.buildOptions.resize(size_t(std::clamp(b, 0, nb)));
                }
            }
            d.isWaterOnly = d.minWaterDepth > 0.5f ||
                            contains(d.lowerName, "uw") || contains(d.lowerName, "plat") ||
                            contains(d.lowerName, "frt") || contains(d.lowerName, "naval") ||
                            contains(d.lowerName, "ship");
            d.isBaseBuilder = contains(d.lowerName, "respawn") ||
                              contains(d.lowerName, "basebuilder") ||
                              (d.isBuilder && d.buildOptions.empty() && d.canAssist &&
                               d.costMetal <= 5.0f);
            d.isAssistDrone = contains(d.lowerName, "assistdrone") ||
                              contains(d.lowerName, "assistvehicle");
            d.isCommander = contains(d.lowerName, "com") &&
                            !contains(d.lowerName, "effigy");
            d.role = inferRole(d, d.lowerName);
            defs[id] = d;
        }

        pickDefs();
        buildScoutPoints();
        detectWaterNear();
        discovered = true;
    }

    void pickDefs() {
        mexDef = advMexDef = energyDef = advEnergyDef = fusionDef = advancedFusionDef = factoryDef = advFactoryDef = gantDef = -1;
        airFactoryDef = advAirFactoryDef = -1;
        converterDef = advConverterDef = jammerDef = -1;
        constructorDef = defenseDef = heavyDefenseDef = eliteDefenseDef = radarDef = advRadarDef = -1;
        aaDef = heavyAADef = eliteAADef = nanoDef = advNanoDef = -1;
        antinukeDef = nukeDef = lrpcDef = resurrectDef = navalFactoryDef = hoverFactoryDef = hoverCtorDef = -1;
        shieldDef = -1;
        combatDefs.clear();

        // Metal extractor: property first, name fallback.
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            std::string ln = lower(d.name);
            if (d.costMetal <= 0.0f) continue;
            bool mex = d.extractsMetal > 0.0f || contains(ln, "mex");
            if (!mex || d.isBuilder || d.speed > 1.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            if (mexDef < 0 || d.costMetal < defs[mexDef].costMetal) mexDef = d.id;
        }
        if (mexDef < 0) {
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.extractsMetal > 0.0f && d.costMetal > 0.0f && !isWaterOnlyDef(d.id) &&
                    (mexDef < 0 || d.costMetal < defs[mexDef].costMetal))
                    mexDef = d.id;
            }
        }

        // Advanced metal extractor (Moho): same-faction extractor with a
        // genuinely higher extraction rate than T1. BAR also has armed
        // "Exploiter" extractors (armamex/corexp) that cost more than T1 but
        // still extract at the T1 rate; those must not be mistaken for the
        // T2 economy upgrade (armmoho/cormoho/legmoho).
        if (mexDef >= 0) {
            const float t1Cost = defs[mexDef].costMetal;
            const float t1Extract = defs[mexDef].extractsMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.isBuilder || d.speed > 1.0f || d.extractsMetal <= 0.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                if (d.costMetal <= t1Cost * 1.5f) continue;
                if (t1Extract > 0.0f && d.extractsMetal <= t1Extract * 1.5f) continue;
                std::string ln = lower(d.name);
                if (contains(ln, "uw") || contains(ln, "mme") || contains(ln, "under")) continue;
                bool canonical = ln.size() >= 4 && ln.compare(ln.size() - 4, 4, "moho") == 0;
                bool bestCanonical = false;
                if (advMexDef >= 0) {
                    std::string bl = lower(defs[advMexDef].name);
                    bestCanonical = bl.size() >= 4 && bl.compare(bl.size() - 4, 4, "moho") == 0;
                }
                if (advMexDef < 0 ||
                    d.costMetal < defs[advMexDef].costMetal ||
                    (d.costMetal == defs[advMexDef].costMetal && canonical && !bestCanonical) ||
                    (d.costMetal == defs[advMexDef].costMetal && canonical == bestCanonical &&
                     d.name.size() < defs[advMexDef].name.size())) {
                    advMexDef = d.id;
                }
            }
        }

        // Energy: pick wind turbines when the map average wind speed is above
        // 7 (they are much cheaper and stronger there); otherwise solar panels.
        solarDef = windDef = -1;
        energyStorageDef = metalStorageDef = -1;
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f || d.health < 50.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            std::string ln = lower(d.name);
            auto endsWith = [&](const char* suffix) {
                size_t n = std::strlen(suffix);
                return ln.size() >= n && ln.compare(ln.size() - n, n, suffix) == 0;
            };
            // Use actual resource definitions, not broad substrings: "win"
            // previously matched dummy attachment units such as *wings, which
            // made the Arm AI unable to build any power generator at all.
            // BAR solar uses negative energyUpkeep; real wind turbines report
            // a positive wind generator value.
            bool solar = d.energyMake > 0.01f || d.energyUpkeep < -0.01f ||
                         (d.energyMake == 0.0f && d.energyUpkeep == 0.0f && endsWith("solar"));
            if (solar) {
                if (solarDef < 0 || d.costMetal < defs[solarDef].costMetal) solarDef = d.id;
            }
            bool wind = d.windGen > 0.01f ||
                        (d.windGen <= 0.0f && (endsWith("win") || endsWith("wind")));
            if (wind) {
                if (windDef < 0 || d.costMetal < defs[windDef].costMetal) windDef = d.id;
            }
        }
        if (avgWind > 7.0f && windDef >= 0) {
            energyDef = windDef;
            preferWind = true;
        } else {
            energyDef = (solarDef >= 0) ? solarDef : windDef;
            preferWind = false;
        }

        // Energy and metal storage buildings (BAR armestor/corestor etc.):
        // one energy storage catches wind spikes early; metal storage protects
        // a reclaiming bank from overflowing before a T2 transition.
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (d.speed > 1.0f || d.isBuilder || d.costMetal <= 0.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            std::string ln = lower(d.name);
            if (contains(ln, "mstor")) {
                if (metalStorageDef < 0 || d.costMetal < defs[metalStorageDef].costMetal)
                    metalStorageDef = d.id;
            } else if (contains(ln, "estor")) {
                if (energyStorageDef < 0 || d.costMetal < defs[energyStorageDef].costMetal)
                    energyStorageDef = d.id;
            }
        }

        // Advanced energy: BAR's advanced solar (armadvsol/coradvsol/etc.).
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            std::string ln = lower(d.name);
            if (!contains(ln, "advsol")) continue;
            if (advEnergyDef < 0 || d.costMetal < defs[advEnergyDef].costMetal) advEnergyDef = d.id;
        }

        // Fusion reactor: high-output power building (armfus/corfus).
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            std::string ln = lower(d.name);
            if (!contains(ln, "fus") || contains(ln, "uw") || contains(ln, "plat") || contains(ln, "sea")) continue;
            if (advEnergyDef >= 0 && d.costMetal <= defs[advEnergyDef].costMetal * 1.5f) continue;
            if (fusionDef < 0 || d.costMetal < defs[fusionDef].costMetal) fusionDef = d.id;
        }

        // Advanced fusion reactor: "afus" tier above the first fusion.
        if (fusionDef >= 0) {
            const float fusCost = defs[fusionDef].costMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                std::string ln = lower(d.name);
                if (contains(ln, "scav") || contains(ln, "t3")) continue;
                if (!contains(ln, "afus") && !contains(ln, "advfus")) continue;
                if (d.costMetal <= fusCost * 1.15f) continue;
                if (advancedFusionDef < 0 ||
                    d.costMetal < defs[advancedFusionDef].costMetal)
                    advancedFusionDef = d.id;
            }
        }

        // Land factories: bot lab or vehicle plant. Auto follows the cheaper,
        // constructor-heavy bot branch seen in recent high-level games; the
        // lobby option can still force vehicles. Only the canonical BAR land
        // factory names are considered here (Legion's legsplab and
        // legamphlab also contain "lab" but are separate branches).
        {
            auto factoryTypeOf = [](const std::string& ln) -> int {
                static const char* botLabs[] = {
                    "armlab", "armalab", "corlab", "coralab", "leglab", "legalab"
                };
                static const char* vehPlants[] = {
                    "armvp", "armavp", "corvp", "coravp", "legvp", "legavp"
                };
                for (const char* n : botLabs) if (ln == n) return 0;
                for (const char* n : vehPlants) if (ln == n) return 1;
                return -1;
            };
            struct FacCand { int id; int type; float cost; };
            std::vector<FacCand> cands;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d) || !d.isBuilder || d.speed > 1.0f ||
                    d.buildOptions.empty() || d.costMetal <= 0.0f || isWaterOnlyDef(d.id))
                    continue;
                int type = factoryTypeOf(lower(d.name));
                if (type >= 0) cands.push_back({d.id, type, d.costMetal});
            }
            if (!cands.empty()) {
                float minCost = 1e30f;
                for (const FacCand& c : cands) minCost = std::min(minCost, c.cost);
                preferVehicleFactory = (factoryChoiceMode == 1);
                int chosenType = preferVehicleFactory ? 1 : 0;
                float bestCost = 1e30f;
                // T1 tier only; fall back to the other branch if this mod does
                // not expose the requested factory type.
                for (const FacCand& c : cands) {
                    if (c.cost > minCost * 1.5f || c.type != chosenType) continue;
                    if (c.cost < bestCost) { bestCost = c.cost; factoryDef = c.id; }
                }
                if (factoryDef < 0) {
                    bestCost = 1e30f;
                    for (const FacCand& c : cands) {
                        if (c.cost > minCost * 1.5f) continue;
                        if (c.cost < bestCost) { bestCost = c.cost; factoryDef = c.id; }
                    }
                }
                if (factoryDef >= 0) {
                    const float t1Cost = defs[factoryDef].costMetal;
                    // If we fell back to the other branch, use that branch for T2.
                    for (const FacCand& c : cands)
                        if (c.id == factoryDef) chosenType = c.type;
                    bestCost = 1e30f;
                    for (const FacCand& c : cands) {
                        if (c.id == factoryDef || c.cost <= t1Cost * 1.5f || c.type != chosenType)
                            continue;
                        if (c.cost < bestCost) { bestCost = c.cost; advFactoryDef = c.id; }
                    }
                    if (advFactoryDef < 0) {
                        bestCost = 1e30f;
                        for (const FacCand& c : cands) {
                            if (c.id == factoryDef || c.cost <= t1Cost * 1.5f) continue;
                            if (c.cost < bestCost) { bestCost = c.cost; advFactoryDef = c.id; }
                        }
                    }
                }
            }
        }

        // T3 gantry: same-faction expensive static factory (Armada armshltx,
        // Cortex corgant), excluding underwater variants.
        if (advFactoryDef >= 0) {
            const float advCost = defs[advFactoryDef].costMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.id == advFactoryDef || !d.isBuilder || d.speed > 1.0f ||
                    d.buildOptions.empty() || d.costMetal <= advCost * 1.15f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                std::string ln = lower(d.name);
                if ((!contains(ln, "gant") && !contains(ln, "shltx")) || contains(ln, "uw")) continue;
                if (gantDef < 0 || d.costMetal < defs[gantDef].costMetal) gantDef = d.id;
            }
        }

        // Air plants: static builders whose build options contain flying combat
        // units. T1 air plant is cheapest; next cost tier is the advanced air plant.
        {
            std::vector<int> airCandidates;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (!d.isBuilder || d.speed > 1.0f || d.buildOptions.empty() || d.costMetal <= 0.0f) continue;
                if (d.id == factoryDef || d.id == advFactoryDef || d.id == gantDef) continue;
                if (isWaterOnlyDef(d.id)) continue;
                std::string ln = lower(d.name);
                if (contains(ln, "plat")) continue;
                bool hasAirCombat = false;
                for (int opt : d.buildOptions) {
                    auto oit = defs.find(opt);
                    if (oit == defs.end()) continue;
                    const DefInfo& od = oit->second;
                    if (sameFaction(od) && od.isAir && od.canAttack) { hasAirCombat = true; break; }
                }
                if (hasAirCombat) airCandidates.push_back(d.id);
            }
            std::sort(airCandidates.begin(), airCandidates.end(), [&](int a, int b) {
                return defs.at(a).costMetal < defs.at(b).costMetal;
            });
            if (!airCandidates.empty()) {
                airFactoryDef = airCandidates[0];
                const float t1Cost = defs[airFactoryDef].costMetal;
                for (int id : airCandidates) {
                    if (id == airFactoryDef) continue;
                    if (defs[id].costMetal > t1Cost * 1.3f) { advAirFactoryDef = id; break; }
                }
            }
        }

        if (factoryDef >= 0) {
            const DefInfo& f = defs[factoryDef];
            for (int opt : f.buildOptions) {
                auto it = defs.find(opt);
                if (it == defs.end()) continue;
                const DefInfo& d = it->second;
                if (d.costMetal <= 0.0f) continue;
                if (d.isBuilder && d.speed > 1.0f) {
                    if (!isRealConstructorDef(d.id)) continue;
                    if (constructorDef < 0 || d.costMetal < defs[constructorDef].costMetal)
                        constructorDef = d.id;
                } else if (!d.isBuilder && d.canAttack && d.speed > 1.0f) {
                    combatDefs.push_back(d.id);
                }
            }
            std::sort(combatDefs.begin(), combatDefs.end(), [&](int a, int b) {
                return defs[a].costMetal < defs[b].costMetal;
            });
            // Keep the cheapest few combat options for a little variety.
            if (combatDefs.size() > 3) combatDefs.resize(3);
        }

        // Radar / vision support building. Pick the cheap short-range radar
        // and an optional larger/advanced radar tier for late-game coverage.
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (d.isBuilder || d.speed > 1.0f || d.radarRadius <= 0.0f || d.costMetal <= 0.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            if (radarDef < 0 || d.costMetal < defs[radarDef].costMetal) radarDef = d.id;
        }
        if (radarDef >= 0) {
            const float cheapCost = defs[radarDef].costMetal;
            const float cheapRadius = defs[radarDef].radarRadius;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d) || d.id == radarDef) continue;
                if (d.isBuilder || d.speed > 1.0f || d.radarRadius <= cheapRadius * 1.15f || d.costMetal <= cheapCost * 1.5f)
                    continue;
                if (isWaterOnlyDef(d.id)) continue;
                if (advRadarDef < 0 || d.costMetal < defs[advRadarDef].costMetal) advRadarDef = d.id;
            }
        }

        // Static defence: cheapest armed immobile non-builder, excluding
        // dedicated anti-air (handled separately as aaDef).
        for (int pass = 0; pass < 2 && defenseDef < 0; ++pass) {
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.isBuilder || !d.canAttack || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                if (d.extractsMetal > 0.0f || d.energyMake > 0.0f || d.energyUpkeep < -0.01f || d.windGen > 0.01f) continue;
                if (pass == 0 && d.role == UnitRole::AntiAir) continue;
                std::string ln = lower(d.name);
                if (contains(ln, "solar") || contains(ln, "win")) continue;
                if (defenseDef < 0 || d.costMetal < defs[defenseDef].costMetal) defenseDef = d.id;
            }
        }

        // Secondary heavy / anti-swarm tower (Arm beamer / Cortex heavy laser):
        // mix a heavier tower in with the cheap light laser tower.
        if (defenseDef >= 0) {
            float lightCost = defs[defenseDef].costMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.isBuilder || !d.canAttack || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                if (d.extractsMetal > 0.0f || d.energyMake > 0.0f || d.energyUpkeep < -0.01f ||
                    d.windGen > 0.01f) continue;
                if (d.role == UnitRole::AntiAir || d.antiAirOnly) continue;
                std::string ln = lower(d.name);
                if (contains(ln, "solar") || contains(ln, "win") || contains(ln, "rad") ||
                    contains(ln, "jam") || contains(ln, "silo") || contains(ln, "anti"))
                    continue;
                if (d.costMetal < lightCost * 1.5f) continue;
                if (heavyDefenseDef < 0 || d.costMetal < defs[heavyDefenseDef].costMetal)
                    heavyDefenseDef = d.id;
            }
        }
        // Highest affordable T2/T3 ground tower tier (expensive static gun,
        // excluding strategic LRPC-scale emplacements and eco/radar devices).
        if (heavyDefenseDef >= 0) {
            const float heavyCost = defs[heavyDefenseDef].costMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.isBuilder || !d.canAttack || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                if (d.extractsMetal > 0.0f || d.energyMake > 0.0f || d.energyUpkeep < -0.01f ||
                    d.windGen > 0.01f) continue;
                if (d.role == UnitRole::AntiAir || d.antiAirOnly) continue;
                std::string ln = lower(d.name);
                if (contains(ln, "solar") || contains(ln, "win") || contains(ln, "rad") ||
                    contains(ln, "jam") || contains(ln, "silo") || contains(ln, "anti") ||
                    contains(ln, "brtha") || contains(ln, "lrpc"))
                    continue;
                if (d.costMetal >= 2500.0f) continue;
                if (d.costMetal < std::max(heavyCost * 1.8f, heavyCost + 250.0f)) continue;
                if (eliteDefenseDef < 0 || d.costMetal < defs[eliteDefenseDef].costMetal)
                    eliteDefenseDef = d.id;
            }
        }

        // Dedicated static anti-air kept separate from generic defence.
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (d.isBuilder || !d.canAttack || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            if (d.role != UnitRole::AntiAir && !d.antiAirOnly) continue;
            if (aaDef < 0 || d.costMetal < defs[aaDef].costMetal) aaDef = d.id;
        }
        // Secondary medium/heavy anti-air tower (e.g. flak/eradicator/defender
        // tier) mixed with the cheap AA tower after the first pair.
        if (aaDef >= 0) {
            const float lightAACost = defs[aaDef].costMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d) || d.id == aaDef) continue;
                if (d.isBuilder || !d.canAttack || d.speed > 1.0f || d.costMetal <= lightAACost * 1.5f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                if (d.extractsMetal > 0.0f || d.energyMake > 0.0f || d.energyUpkeep < -0.01f ||
                    d.windGen > 0.01f) continue;
                if (d.role != UnitRole::AntiAir && !d.antiAirOnly) continue;
                if (heavyAADef < 0 || d.costMetal < defs[heavyAADef].costMetal) heavyAADef = d.id;
            }
        }
        // Highest affordable T2/T3 static AA tier above the medium/heavy one.
        if (heavyAADef >= 0) {
            const float heavyAACost = defs[heavyAADef].costMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d) || d.id == aaDef || d.id == heavyAADef) continue;
                if (d.isBuilder || !d.canAttack || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                if (d.extractsMetal > 0.0f || d.energyMake > 0.0f || d.energyUpkeep < -0.01f ||
                    d.windGen > 0.01f) continue;
                if (d.role != UnitRole::AntiAir && !d.antiAirOnly) continue;
                if (d.costMetal >= 3000.0f) continue;
                if (d.costMetal < std::max(heavyAACost * 1.7f, heavyAACost + 400.0f)) continue;
                if (eliteAADef < 0 || d.costMetal < defs[eliteAADef].costMetal)
                    eliteAADef = d.id;
            }
        }

        // Build-power support tower (e.g. armnanotc / cornanotc). Prefer the
        // actual nanotc tower over the cost-1 commander base-builder respawn
        // turret (which is spawned by BAR's Lua gadget, not built by us).
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (!d.isBuilder || d.speed > 1.0f || !d.buildOptions.empty() || d.costMetal <= 10.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            std::string ln = lower(d.name);
            if (!contains(ln, "nano")) continue;
            if (nanoDef < 0 || d.costMetal < defs[nanoDef].costMetal) nanoDef = d.id;
        }
        if (nanoDef < 0) {
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (!d.isBuilder || d.speed > 1.0f || !d.buildOptions.empty() || d.costMetal <= 10.0f) continue;
                if (isWaterOnlyDef(d.id) || isBaseBuilderDef(d.id)) continue;
                if (d.buildDistance > 0.0f && d.canAssist) { nanoDef = d.id; break; }
            }
        }
        // Advanced construction turret (e.g. armnanotct2 / cornanotct2) when
        // available from T2 constructors: more build power and range.
        if (nanoDef >= 0) {
            const float baseCost = defs[nanoDef].costMetal;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d) || d.id == nanoDef) continue;
                if (!d.isBuilder || d.speed > 1.0f || !d.buildOptions.empty() || !d.canAssist ||
                    d.buildDistance <= 0.0f || d.costMetal <= baseCost * 1.5f)
                    continue;
                if (isWaterOnlyDef(d.id) || isBaseBuilderDef(d.id)) continue;
                std::string ln = lower(d.name);
                if (!contains(ln, "nano")) continue;
                if (contains(ln, "plat")) continue;
                if (advNanoDef < 0 || d.costMetal < defs[advNanoDef].costMetal) advNanoDef = d.id;
            }
        }

        // Anti-nuke launcher, nuclear silo, long-range artillery (LRPC) and
        // resurrection builders. Pick the cheapest matching land building in
        // our faction instead of relying on unordered_map iteration order.
        {
            auto cheaper = [&](int current, const DefInfo& d) {
                return current < 0 || d.costMetal < defs.at(current).costMetal;
            };
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (isWaterOnlyDef(d.id)) continue;
                std::string ln = lower(d.name);
                if (d.canResurrect && d.isBuilder && d.speed > 1.0f) {
                    // Exclude BAR's scavenger assist drone decoy (matches
                    // faction prefix but is not a playable resurrection bot).
                    if (contains(ln, "scav") || contains(ln, "assist") ||
                        contains(ln, "drone"))
                        continue;
                    if (cheaper(resurrectDef, d)) resurrectDef = d.id;
                }
                if (d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                bool antiName = contains(ln, "amd") || contains(ln, "fmd") || contains(ln, "abm") ||
                                ln == "armada_citadel" || ln == "cortex_prevailer";
                if (antiName && !contains(ln, "ship") && !contains(ln, "mech") &&
                    !contains(ln, "sub") && !contains(ln, "tank") && cheaper(antinukeDef, d))
                    antinukeDef = d.id;
                if (contains(ln, "silo") && cheaper(nukeDef, d)) nukeDef = d.id;
                bool lrpcName = contains(ln, "brtha") || contains(ln, "buzz") ||
                                contains(ln, "lrpc") || ln == "armada_basilica" ||
                                ln == "cortex_calamity" || ln == "legion_olympus";
                if (lrpcName && d.weaponRange >= 900.0f && cheaper(lrpcDef, d)) lrpcDef = d.id;
            }
        }
        // Fallback: identify stockpile buildings by their stockpile weapon
        // (interceptor -> anti-nuke, otherwise nuke launcher) if names missed.
        if ((antinukeDef < 0 || nukeDef < 0) && cb->UnitDef_getStockpileDef) {
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d) || d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id) || !d.stockpileKnown || d.stockpileDef < 0) continue;
                bool interceptor = cb->WeaponDef_getInterceptor &&
                                   cb->WeaponDef_getInterceptor(aiId, d.stockpileDef) > 0;
                if (interceptor) {
                    if (antinukeDef < 0 || d.costMetal < defs[antinukeDef].costMetal) antinukeDef = d.id;
                } else {
                    if (nukeDef < 0 || d.costMetal < defs[nukeDef].costMetal) nukeDef = d.id;
                }
            }
        }

        // Naval factory: cheapest watermarking builder with build options.
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (!d.isBuilder || d.speed > 1.0f || d.buildOptions.empty() || d.costMetal <= 0.0f) continue;
            if (!isWaterOnlyDef(d.id)) continue;
            if (navalFactoryDef < 0 || d.costMetal < defs[navalFactoryDef].costMetal)
                navalFactoryDef = d.id;
        }

        // Hover plant + hover constructor (armhp/armch, corhp/corch, leghp/legch):
        // lets builders reach island metal spots across water.
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (!d.isBuilder || d.speed > 1.0f || d.buildOptions.empty() || d.costMetal <= 0.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            std::string ln = lower(d.name);
            if (ln.size() < 2 || ln.compare(ln.size() - 2, 2, "hp") != 0) continue;
            if (contains(ln, "fhp")) continue;
            if (hoverFactoryDef < 0 || d.costMetal < defs[hoverFactoryDef].costMetal)
                hoverFactoryDef = d.id;
        }
        if (hoverFactoryDef >= 0) {
            for (int opt : defs[hoverFactoryDef].buildOptions) {
                auto oit = defs.find(opt);
                if (oit == defs.end()) continue;
                const DefInfo& d = oit->second;
                if (!sameFaction(d) || !d.isBuilder || d.speed <= 1.0f) continue;
                bool hasCore = false;
                for (int bo : d.buildOptions) if (bo == mexDef || bo == energyDef || bo == factoryDef) { hasCore = true; break; }
                std::string ln = lower(d.name);
                bool nameOk = ln.size() >= 2 && ln.compare(ln.size() - 2, 2, "ch") == 0;
                if (!hasCore && !nameOk) continue;
                if (hoverCtorDef < 0 || d.costMetal < defs[hoverCtorDef].costMetal) hoverCtorDef = d.id;
            }
        }

        // Metal converters / makers: static buildings that produce metal from
        // surplus energy (armmakr/cormakr, advanced armmmkr/cormmkr).
        {
            std::vector<int> conv;
            for (auto& kv : defs) {
                const DefInfo& d = kv.second;
                if (!sameFaction(d)) continue;
                if (d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
                if (isWaterOnlyDef(d.id)) continue;
                std::string ln = lower(d.name);
                if (contains(ln, "uw") || contains(ln, "plat") || contains(ln, "sea")) continue;
                if (d.metalMake <= 0.01f && !contains(ln, "makr") && !contains(ln, "mmkr") &&
                    !contains(ln, "fmkr") && !contains(ln, "econv")) continue;
                conv.push_back(d.id);
            }
            std::sort(conv.begin(), conv.end(), [&](int a, int b) {
                return defs.at(a).costMetal < defs.at(b).costMetal;
            });
            if (!conv.empty()) {
                converterDef = conv[0];
                const float t1Cost = defs[converterDef].costMetal;
                for (int id : conv) {
                    if (id == converterDef) continue;
                    if (defs[id].costMetal > t1Cost * 1.4f) { advConverterDef = id; break; }
                }
            }
        }

        // Shield generator: cheapest same-faction static building with a shield.
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d) || d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
            if (d.shieldRadius <= 1.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            if (shieldDef < 0 || d.costMetal < defs[shieldDef].costMetal) shieldDef = d.id;
        }

        // Static jammer building (jammer radius from the unit def).
        for (auto& kv : defs) {
            const DefInfo& d = kv.second;
            if (!sameFaction(d)) continue;
            if (d.isBuilder || d.speed > 1.0f || d.costMetal <= 0.0f) continue;
            if (isWaterOnlyDef(d.id)) continue;
            std::string ln = lower(d.name);
            if (d.jammerRadius <= 0.0f && !contains(ln, "jamt") && !contains(ln, "jam")) continue;
            if (contains(ln, "uw") || contains(ln, "plat") || contains(ln, "sea")) continue;
            if (jammerDef < 0 || d.costMetal < defs[jammerDef].costMetal) jammerDef = d.id;
        }

        // Converter economics: capacity (energy per second at full load) and
        // efficiency (metal per energy). UnitDef_getUpkeep carries converter
        // capacity in BAR; keep conservative fallbacks when a callback omits it.
        auto initConverterMeta = [&](int id, float fallbackCap) {
            if (id < 0) return;
            auto it = defs.find(id);
            if (it == defs.end()) return;
            DefInfo& d = it->second;
            d.converterCapacity = d.energyUpkeep >= 20.0f ? d.energyUpkeep : fallbackCap;
            if (d.converterCapacity > 0.01f && d.metalMake > 0.01f)
                d.converterRatio = d.metalMake / d.converterCapacity;
        };
        initConverterMeta(converterDef, 70.0f);
        initConverterMeta(advConverterDef, 600.0f);
        {
            char cbuf[160];
            std::snprintf(cbuf, sizeof(cbuf),
                          "converter economics: basic cap=%.0f ratio=%.4f adv cap=%.0f ratio=%.4f",
                          converterDef >= 0 ? defs[converterDef].converterCapacity : 0.0f,
                          converterDef >= 0 ? defs[converterDef].converterRatio : 0.0f,
                          advConverterDef >= 0 ? defs[advConverterDef].converterCapacity : 0.0f,
                          advConverterDef >= 0 ? defs[advConverterDef].converterRatio : 0.0f);
            log(cbuf);
        }
        {
            char buf[2048];
            std::snprintf(buf, sizeof(buf),
                      "team=%d faction=%s home=(%.0f,%.0f) defs=%zu mex=%d mex2=%d energy=%d advEnergy=%d fusion=%d advFusion=%d factory=%d advFactory=%d gant=%d air=%d advAir=%d conv=%d advConv=%d jam=%d ctor=%d defense=%d aa=%d radar=%d nano=%d advNano=%d shield=%d anti=%d nuke=%d lrpc=%d combat=%zu",
                      team, factionPrefix.c_str(), home[0], home[2], defs.size(), mexDef, advMexDef, energyDef,
                      advEnergyDef, fusionDef, advancedFusionDef, factoryDef, advFactoryDef, gantDef,
                      airFactoryDef, advAirFactoryDef,
                      converterDef, advConverterDef, jammerDef, constructorDef, defenseDef,
                      aaDef, radarDef, nanoDef, advNanoDef, shieldDef, antinukeDef, nukeDef, lrpcDef,
                      combatDefs.size());
            log(buf);
            std::snprintf(buf, sizeof(buf),
                      "team=%d defnames mex=%s(%d) energy=%s(%d) factory=%s(%d) advFactory=%s(%d) gantry=%s(%d) fusion=%s(%d) advFusion=%s(%d) air=%s(%d) advAir=%s(%d) conv=%s(%d) ctor=%s(%d) nano=%s(%d) advNano=%s(%d) defense=%s(%d) aa=%s(%d) radar=%s(%d) shield=%s(%d) combat0=%s(%d) anti=%s(%d) nuke=%s(%d) lrpc=%s(%d) res=%s(%d) naval=%s(%d)",
                      team, defName(mexDef).c_str(), mexDef, defName(energyDef).c_str(), energyDef,
                      defName(factoryDef).c_str(), factoryDef,
                      defName(advFactoryDef).c_str(), advFactoryDef,
                      defName(gantDef).c_str(), gantDef,
                      defName(fusionDef).c_str(), fusionDef,
                      defName(advancedFusionDef).c_str(), advancedFusionDef,
                      defName(airFactoryDef).c_str(), airFactoryDef,
                      defName(advAirFactoryDef).c_str(), advAirFactoryDef,
                      defName(converterDef).c_str(), converterDef,
                      defName(constructorDef).c_str(), constructorDef, defName(nanoDef).c_str(), nanoDef,
                      defName(advNanoDef).c_str(), advNanoDef,
                      defName(defenseDef).c_str(), defenseDef, defName(aaDef).c_str(), aaDef,
                      defName(radarDef).c_str(), radarDef,
                      defName(shieldDef).c_str(), shieldDef,
                      combatDefs.empty() ? "?" : defName(combatDefs[0]).c_str(),
                      combatDefs.empty() ? -1 : combatDefs[0],
                      defName(antinukeDef).c_str(), antinukeDef,
                      defName(nukeDef).c_str(), nukeDef,
                      defName(lrpcDef).c_str(), lrpcDef,
                      defName(resurrectDef).c_str(), resurrectDef,
                      defName(navalFactoryDef).c_str(), navalFactoryDef);
            log(buf);
        }
    }

    void discoverMetalSpots() {
        metalSpots.clear();
        metalSpotsByHome.clear();
        if (metalId < 0) {
            metalSpotsScanned = true;
            return;
        }

        // BAR's API Resource Spot Finder publishes the canonical metal spots
        // (including exact extractor build positions) through GameRulesParams.
        // Map_getResourceMapSpotsPositions uses Recoil's convolution analyzer,
        // which can return positions ~80 elmos off the actual metal patch; BAR's
        // "Deny Invalid Mex Orders" gadget may reject or redirect those orders.
        std::vector<float> raw;
        bool usedRules = false;
        if (cb->Game_getRulesParamFloat) {
            int n = int(cb->Game_getRulesParamFloat(aiId, "mex_count", -1.0f));
            if (n > 0 && n <= 512) {
                raw.reserve(size_t(n) * 3);
                for (int i = 1; i <= n; ++i) {
                    char xn[48], yn[48], zn[48];
                    std::snprintf(xn, sizeof(xn), "mex_x%d", i);
                    std::snprintf(yn, sizeof(yn), "mex_y%d", i);
                    std::snprintf(zn, sizeof(zn), "mex_z%d", i);
                    float x = cb->Game_getRulesParamFloat(aiId, xn, -1.0f);
                    float y = cb->Game_getRulesParamFloat(aiId, yn, 0.0f);
                    float z = cb->Game_getRulesParamFloat(aiId, zn, -1.0f);
                    if (x < 0.0f || z < 0.0f) continue;
                    raw.push_back(x);
                    raw.push_back(y);
                    raw.push_back(z);
                }
                usedRules = !raw.empty();
                if (usedRules) log("metal spots source=lua gp");
            }
        }

        if (!usedRules) {
            if (!cb->Map_getResourceMapSpotsPositions) {
                metalSpotsScanned = true;
                return;
            }
            int floats = cb->Map_getResourceMapSpotsPositions(aiId, metalId, nullptr, 0);
            if (floats <= 0) {
                if (++metalSpotAttempts >= 30) metalSpotsScanned = true;
                return;
            }
            floats = std::min(floats, 16384);
            raw.resize(size_t(floats));
            int got = cb->Map_getResourceMapSpotsPositions(aiId, metalId, raw.data(), floats);
            if (got <= 0) {
                if (++metalSpotAttempts >= 30) metalSpotsScanned = true;
                return;
            }
            raw.resize(size_t(std::min(floats, got)));
        }

        struct TempSpot { int x, z; float d; };
        std::vector<TempSpot> tmp;
        tmp.reserve(raw.size() / 3);
        bool usedAny = false;
        for (size_t i = 0; i + 2 < raw.size(); i += 3) {
            float x = raw[i];
            float z = raw[i + 2];
            float dx = x - home[0], dz = z - home[2];
            tmp.push_back({int(std::lround(x * 10.0f)), int(std::lround(z * 10.0f)), dx * dx + dz * dz});
            usedAny = true;
        }
        if (!usedAny) {
            if (!usedRules && ++metalSpotAttempts >= 30) metalSpotsScanned = true;
            return;
        }
        if (landReach.empty()) buildLandReach();
        std::sort(tmp.begin(), tmp.end(), [](const TempSpot& a, const TempSpot& b) { return a.d < b.d; });
        for (const TempSpot& t : tmp) {
            metalSpots.push_back(t.x);
            metalSpots.push_back(t.z);
            metalSpotsByHome.push_back(int(metalSpotsByHome.size()));
        }
        spotHomeIndex.assign(metalSpots.size() / 2, -1);
        for (int si = 0; si < int(metalSpotsByHome.size()); ++si) {
            int idx = metalSpotsByHome[size_t(si)];
            if (idx >= 0 && idx < int(spotHomeIndex.size()))
                spotHomeIndex[size_t(idx)] = si;
        }
        spotHeat.assign(metalSpotsByHome.size(), 0.0f);
        spotLostFrame.assign(metalSpotsByHome.size(), -100000);
        spotClaimCacheFrame = -1;
        spotClaimedTick.clear();
        spotBuildMemo.assign(metalSpots.size() / 2, -1);
        spotLandMemo.assign(metalSpots.size() / 2, -1);
        metalSpotReconFrame.assign(metalSpots.size() / 2, -100000);
        spotClaimRebuilds = spotClaimHits = spotMemoHits = 0;
        metalSpotsScanned = true;
        log("metal spots: " + std::to_string(metalSpotsByHome.size()) + (usedRules ? " (lua)" : " (map)"));
    }

    void buildScoutPoints() {
        scoutPoints.clear();
        auto addPoint = [&](float x, float z) {
            if (x < 260.0f || z < 260.0f || x > mapW - 260.0f || z > mapH - 260.0f) return;
            if (cb->Map_getElevationAt && cb->Map_getElevationAt(aiId, x, z) < 1.0f) return;
            for (const auto& p : scoutPoints) {
                if (dist2D(p.first, p.second, x, z) < 650.0f) return;
            }
            scoutPoints.push_back({x, z});
        };

        // Opposite start position first: this is the most likely enemy base.
        addPoint(enemyBase[0], enemyBase[2]);

        std::vector<std::pair<float, float>> grid;
        int cols = std::clamp(int(std::round(mapW / 1800.0f)), 3, 6);
        int rows = std::clamp(int(std::round(mapH / 1800.0f)), 3, 6);
        float cw = mapW / float(cols);
        float ch = mapH / float(rows);
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                float x = (float(c) + 0.5f) * cw;
                float z = (float(r) + 0.5f) * ch;
                if (dist2D(x, z, home[0], home[2]) < 1100.0f) continue;
                if (cb->Map_getElevationAt && cb->Map_getElevationAt(aiId, x, z) < 1.0f) continue;
                grid.push_back({x, z});
            }
        }
        // Search the enemy half/near the likely base first, then sweep outward.
        std::sort(grid.begin(), grid.end(), [&](const auto& a, const auto& b) {
            return dist2D(a.first, a.second, enemyBase[0], enemyBase[2]) <
                   dist2D(b.first, b.second, enemyBase[0], enemyBase[2]);
        });
        for (const auto& p : grid) addPoint(p.first, p.second);

        if (scoutPoints.empty()) addPoint(mapW * 0.5f, mapH * 0.5f);
        if (scoutPoints.empty()) scoutPoints.push_back({enemyBase[0], enemyBase[2]});
        scoutIdx = 0;
        scoutTargetFrame = -1;
        scoutPointVisitedFrame.assign(scoutPoints.size(), -100000);
    }

    void updateScoutTarget() {
        if (scoutPoints.empty()) return;
        if (scoutIdx >= scoutPoints.size()) scoutIdx = 0;
        if (scoutTargetFrame < 0) {
            scoutTargetFrame = frame;
            return;
        }
        const auto& p = scoutPoints[scoutIdx];
        bool reached = false;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt) continue;
            if (dist2D(u.x, u.z, p.first, p.second) < 650.0f) { reached = true; break; }
        }
        if (reached) scoutPointVisitedFrame[scoutIdx] = frame;
        bool timedOut = (frame - scoutTargetFrame > 900) && enemies.empty();
        if (reached || timedOut) {
            // Information-value scout selection: prefer points not visited
            // recently and points near remembered enemy structures or
            // unclaimed extractor spots rather than cycling blindly.
            int bestIdx = -1;
            float bestVal = -1e30f;
            for (int i = 0; i < int(scoutPoints.size()); ++i) {
                if (i == int(scoutIdx) && scoutPoints.size() > 1) continue;
                int lastVisited = (i < int(scoutPointVisitedFrame.size()))
                                      ? scoutPointVisitedFrame[i] : -100000;
                float ageVal = std::min(3600.0f, float(frame - lastVisited)) / 60.0f;
                float px = scoutPoints[i].first, pz = scoutPoints[i].second;
                float val = ageVal;
                for (const EnemyStructureMemory& m : enemyStructureMemory) {
                    if (frame - m.frame > 2400) continue;
                    if (dist2D(px, pz, m.x, m.z) < 1200.0f) val += 18.0f;
                }
                val -= dist2D(px, pz, home[0], home[2]) * 0.0015f;
                if (val > bestVal) { bestVal = val; bestIdx = i; }
            }
            if (bestIdx >= 0) scoutIdx = size_t(bestIdx);
            else scoutIdx = (scoutIdx + 1) % scoutPoints.size();
            scoutTargetFrame = frame;
            if (frame - lastScoutPickLogFrame >= 300) {
                lastScoutPickLogFrame = frame;
                char spbuf[180];
                std::snprintf(spbuf, sizeof(spbuf),
                              "scout pick: point=%d at (%.0f,%.0f) infoValue=%.1f",
                              int(scoutIdx), scoutPoints[scoutIdx].first,
                              scoutPoints[scoutIdx].second, bestVal);
                log(spbuf);
            }
        }
    }

    float spotX(int idx) const { return float(metalSpots[idx * 2]) / 10.0f; }
    float spotZ(int idx) const { return float(metalSpots[idx * 2 + 1]) / 10.0f; }

    void collectUnits() {
        ownUnits.clear();
        commanderUnitIds.clear();
        neutralUnitsCache.clear();
        neutralUnitsCacheValid = false;
        allyExtractors.clear();
        allyStructures.clear();
        allyStructureInfo.clear();
        allyArmyPoints.clear();
        otherTeamExtractors.clear();
        humanStructures.clear();
        if (!cb->getFriendlyUnits) return;
        int n = cb->getFriendlyUnits(aiId, unitBuffer, UNIT_BUFFER);
        n = std::clamp(n, 0, UNIT_BUFFER);
        ownUnits.reserve(n);
        for (int i = 0; i < n; ++i) {
            int id = unitBuffer[i];
            int def = unitDefOf(id);
            auto it = defs.find(def);
            if (it == defs.end()) continue;
            if (!isOwnUnit(id)) {
                // Remember allied-team extractors so we do not try to build a
                // competing mex on the same spot (common in 2v2/3v3/4v4).
                const DefInfo& ad = it->second;
                const std::string& aln = ad.lowerName;
                float apos[3] = {0, 0, 0};
                if (cb->Unit_getPos) cb->Unit_getPos(aiId, id, apos);
                if (ad.extractsMetal > 0.0f || contains(aln, "mex") || contains(aln, "moho")) {
                    float bx = apos[0], bz = apos[2];
                    extractorBasePos(def, apos[0], apos[2], bx, bz);
                    allyExtractors.push_back({bx, bz});
                    otherTeamExtractors.push_back({bx, bz});
                }
                // Detect allied human bases: never drop our buildings inside a
                // human teammate's base. Teams without an AI controller are
                // controlled by a player; collect their structures/commanders.
                int ut = unitTeamOf(id);
                bool aiControlled = true;
                if (cb->Team_hasAIController) aiControlled = cb->Team_hasAIController(aiId, ut);
                if (!aiControlled && humanStructures.size() < 160 &&
                    (ad.speed <= 1.0f || contains(aln, "com"))) {
                    humanStructures.push_back({apos[0], apos[2]});
                }
                // Remember allied AI/human static positions so an attack on a
                // nearby ally base can draw a small support force when our own
                // base is quiet.
                if (allyStructures.size() < 200 &&
                    (ad.speed <= 1.0f || ad.isBuilder ||
                     ad.extractsMetal > 0.0f)) {
                    allyStructures.push_back({apos[0], apos[2]});
                }
                if (allyStructureInfo.size() < 256 && apos[0] > 0.0f &&
                    apos[2] > 0.0f) {
                    AllyStructureInfo ai;
                    ai.id = id; ai.defId = def; ai.x = apos[0]; ai.z = apos[2];
                    ai.isDefense = ad.canAttack && ad.speed <= 1.0f;
                    ai.isExtractor = ad.extractsMetal > 0.0f || contains(aln, "mex") ||
                                     contains(aln, "moho");
                    ai.isFactory = ad.isBuilder && ad.speed <= 1.0f &&
                                   !ad.buildOptions.empty();
                    ai.isNano = contains(aln, "nano");
                    if (ai.isDefense || ai.isExtractor || ai.isFactory ||
                        ai.isNano || ad.speed <= 1.0f)
                        allyStructureInfo.push_back(ai);
                }
                if (ad.canAttack && !ad.isBuilder && ad.speed > 1.0f && apos[0] > 0.0f &&
                    apos[2] > 0.0f && allyArmyPoints.size() < 128)
                    allyArmyPoints.push_back({apos[0], apos[2]});
                continue;
            }
            const DefInfo& d = it->second;

            float pos[3] = {0, 0, 0};
            if (cb->Unit_getPos) cb->Unit_getPos(aiId, id, pos);

            UnitInfo u;
            u.id = id;
            u.def = def;
            u.x = pos[0]; u.y = pos[1]; u.z = pos[2];
            u.beingBuilt = cb->Unit_isBeingBuilt ? cb->Unit_isBeingBuilt(aiId, id) : false;
            u.stunned = cb->Unit_isParalyzed ? cb->Unit_isParalyzed(aiId, id) : false;
            u.commands = cb->Unit_getCurrentCommands ? cb->Unit_getCurrentCommands(aiId, id) : 0;
            u.isFactory = d.isBuilder && d.speed <= 1.0f && !d.buildOptions.empty();
            u.isMobileBuilder = d.isBuilder && d.speed > 1.0f;
            const std::string& ln = d.lowerName;
            u.isExtractor = d.extractsMetal > 0.0f || contains(ln, "mex");
            if (u.isExtractor) {
                float bx = u.x, bz = u.z;
                if (extractorBasePos(def, u.x, u.z, bx, bz)) { u.x = bx; u.z = bz; }
            }
            u.isEnergy = !d.isBuilder && d.speed <= 1.0f &&
                         (d.energyMake > 0.01f || d.energyUpkeep < -0.01f || d.windGen > 0.01f ||
                          contains(ln, "solar") || contains(ln, "win") || contains(ln, "fus"));
            u.isCombat = !d.isBuilder && d.canAttack && d.speed > 1.0f;
            u.isDefense = !d.isBuilder && d.canAttack && d.speed <= 1.0f;
            u.isConstructor = !u.beingBuilt && u.isMobileBuilder && isRealConstructorDef(def);
            u.role = d.role;
            if (u.isMobileBuilder && d.isCommander) commanderUnitIds.push_back(id);
            u.maxHealth = cb->Unit_getMaxHealth ? cb->Unit_getMaxHealth(aiId, id) : d.health;
            if (u.maxHealth <= 0.0f) u.maxHealth = d.health;
            u.health = cb->Unit_getHealth ? cb->Unit_getHealth(aiId, id) : u.maxHealth;
            if (u.health <= 0.0f || u.health > u.maxHealth) u.health = u.maxHealth;
            ownUnits.push_back(u);
        }
        ownUnitGrid.clear();
        for (size_t i = 0; i < ownUnits.size(); ++i)
            ownUnitGrid.add(int(i), ownUnits[i].x, ownUnits[i].z);
        // BAR hides under-construction nanoframes (and any extractor still in
        // its first 5%) from getFriendlyUnits as neutral units. Two allied AIs
        // otherwise both race to the same metal spot and their build orders
        // fail/disappear. Record neutral extractor nanoframes from every team
        // so isSpotClaimed skips those spots.
        if (cb->getNeutralUnits && cb->Unit_getDef && cb->Unit_getPos) {
            neutralUnitsCacheValid = true;
            int nn = cb->getNeutralUnits(aiId, unitBuffer, UNIT_BUFFER);
            nn = std::clamp(nn, 0, UNIT_BUFFER);
            neutralUnitsCache.reserve(size_t(nn));
            for (int i = 0; i < nn; ++i) {
                int uid = unitBuffer[i];
                int udef = unitDefOf(uid);
                auto nit = defs.find(udef);
                if (nit == defs.end()) continue;
                const DefInfo& nd = nit->second;
                if (!(nd.isBuilder || nd.speed <= 1.0f || nd.extractsMetal > 0.0f))
                    continue;
                float npos[3] = {0.0f, 0.0f, 0.0f};
                cb->Unit_getPos(aiId, uid, npos);
                neutralUnitsCache.push_back({udef, npos[0], npos[2]});
                const std::string& nln = nd.lowerName;
                if (!(nd.extractsMetal > 0.0f || contains(nln, "mex") || contains(nln, "moho")))
                    continue;
                float bx = npos[0], bz = npos[2];
                if (extractorBasePos(udef, npos[0], npos[2], bx, bz)) {}
                allyExtractors.push_back({bx, bz});
                int nteam = cb->Unit_getTeam ? unitTeamOf(uid) : -1;
                if (nteam != team) otherTeamExtractors.push_back({bx, bz});
            }
        }
    }

    void collectEnemies() {
        enemies.clear();
        if (!cb->getEnemyUnitsInRadarAndLos) return;
        int n = cb->getEnemyUnitsInRadarAndLos(aiId, enemyBuffer, UNIT_BUFFER);
        n = std::clamp(n, 0, UNIT_BUFFER);
        if (n > 512) n = 512;
        enemies.reserve(n);
        for (int i = 0; i < n; ++i) {
            int id = enemyBuffer[i];
            float pos[3] = {0, 0, 0};
            if (cb->Unit_getPos) cb->Unit_getPos(aiId, id, pos);
            float power = 10.0f;
            bool isAir = false;
            bool isEconomy = false, isConstructor = false, isExtractor = false;
            bool isNuke = false, isAntiNuke = false;
            int enemyDef = -1;
            float maxHealth = 0.0f, health = 0.0f;
            UnitRole role = UnitRole::Other;
            if (cb->Unit_getDef) {
                enemyDef = unitDefOf(id);
                auto dit = defs.find(enemyDef);
                if (dit != defs.end()) {
                    const DefInfo& d = dit->second;
                    if (d.costMetal > 1.0f) power = d.costMetal;
                    isAir = d.isAir;
                    maxHealth = d.health;
                    role = d.role;
                    const std::string& ln = d.lowerName;
                    isConstructor = d.isBuilder && d.speed > 1.0f;
                    isExtractor = d.extractsMetal > 0.0f || contains(ln, "mex") || contains(ln, "moho");
                    isNuke = contains(ln, "silo") || ln == "armada_armageddon" || ln == "cortex_apocalypse";
                    isAntiNuke = contains(ln, "amd") || contains(ln, "fmd") || contains(ln, "abm");
                    isEconomy = d.isBuilder || isExtractor || d.energyMake > 0.01f ||
                                d.energyUpkeep < -0.01f || d.windGen > 0.01f ||
                                contains(ln, "solar") || contains(ln, "win") ||
                                contains(ln, "fus") || contains(ln, "makr") ||
                                contains(ln, "mmkr") || contains(ln, "radar");
                }
            }
            if (cb->Unit_getMaxHealth) maxHealth = cb->Unit_getMaxHealth(aiId, id);
            health = cb->Unit_getHealth ? cb->Unit_getHealth(aiId, id) : maxHealth;
            if (health <= 0.0f || (maxHealth > 0.0f && health > maxHealth)) health = maxHealth;
            EnemyInfo e;
            e.id = id; e.def = enemyDef; e.x = pos[0]; e.y = pos[1]; e.z = pos[2];
            if (isExtractor) {
                float bx = e.x, bz = e.z;
                if (extractorBasePos(enemyDef, e.x, e.z, bx, bz)) { e.x = bx; e.z = bz; }
            }
            e.power = power; e.isAir = isAir; e.health = health;
            e.maxHealth = maxHealth; e.role = role;
            e.isEconomy = isEconomy; e.isConstructor = isConstructor; e.isExtractor = isExtractor;
            e.isNuke = isNuke; e.isAntiNuke = isAntiNuke;
            e.seenLos = true; e.radarOnly = false;
            classifyContact(e.x, e.z, isAir, e.seenLos, e.radarOnly);
            enemies.push_back(e);
        }
        enemyGrid.clear();
        for (size_t i = 0; i < enemies.size(); ++i)
            enemyGrid.add(int(i), enemies[i].x, enemies[i].z);
    }

    bool enemyIsOnWater(const EnemyInfo& e) const {
        if (e.isAir) return false;
        if (e.waterCheckFrame != frame) {
            e.waterCheckFrame = frame;
            e.onWater = cb->Map_getElevationAt &&
                        cb->Map_getElevationAt(aiId, e.x, e.z) < -1.0f;
        }
        return e.onWater;
    }

    void chooseRallyPoint() {
        rally[0] = home[0];
        rally[2] = home[2];
        float dx = enemyBase[0] - home[0];
        float dz = enemyBase[2] - home[2];
        float len = std::sqrt(dx * dx + dz * dz);
        float baseAng = (len > 1.0f) ? std::atan2(dz, dx) : 0.0f;
        bool found = false;
        float bestX = home[0], bestZ = home[2];
        if (cb->Map_getElevationAt && len > 1.0f) {
            static const float offsets[] = {0.0f, 0.35f, -0.35f, 0.70f, -0.70f,
                                            1.05f, -1.05f, 1.45f, -1.45f, 2.0f, -2.0f,
                                            2.6f, -2.6f, PI};
            static const float radii[] = {720.0f, 620.0f, 840.0f, 540.0f};
            float bestScore = 1e30f;
            for (float r : radii) {
                for (float off : offsets) {
                    float a = baseAng + off;
                    float x = home[0] + std::cos(a) * r;
                    float z = home[2] + std::sin(a) * r;
                    if (!isUnitOpenGround(x, z, 100.0f, 52.0f)) continue;
                    if (pathCrossesWater(home[0], home[2], x, z)) continue;
                    float score = std::fabs(off) * 120.0f + std::fabs(r - 720.0f);
                    if (score < bestScore) {
                        bestScore = score;
                        bestX = x; bestZ = z; found = true;
                    }
                }
                if (found) break;
            }
        }
        if (found) { rally[0] = bestX; rally[2] = bestZ; }
        float bdx = enemyBase[0] - home[0];
        float bdz = enemyBase[2] - home[2];
        float blen = std::sqrt(bdx * bdx + bdz * bdz);
        if (blen > 1.0f) {
            // Snap the base axis to the nearest cardinal so grid clusters and
            // heavy-power bands stay flush with the world/street grid instead
            // of staircasing diagonally.
            if (std::fabs(bdx) >= std::fabs(bdz)) {
                baseAxisX = (bdx >= 0.0f) ? 1.0f : -1.0f;
                baseAxisZ = 0.0f;
            } else {
                baseAxisX = 0.0f;
                baseAxisZ = (bdz >= 0.0f) ? 1.0f : -1.0f;
            }
        }
        rally[1] = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, rally[0], rally[2]) : home[1];
        char rbuf[128];
        std::snprintf(rbuf, sizeof(rbuf), "base rally at (%.0f,%.0f) axis=(%.2f,%.2f) fallback=%d",
                      rally[0], rally[2], baseAxisX, baseAxisZ, int(!found));
        log(rbuf);
    }

    float dist2D(float ax, float az, float bx, float bz) const {
        float dx = ax - bx, dz = az - bz;
        return std::sqrt(dx * dx + dz * dz);
    }

    float clampMapX(float v, float margin) const {
        float hi = std::max(margin, mapW - margin);
        if (!std::isfinite(v)) return margin;
        return std::clamp(v, margin, hi);
    }

    float clampMapZ(float v, float margin) const {
        float hi = std::max(margin, mapH - margin);
        if (!std::isfinite(v)) return margin;
        return std::clamp(v, margin, hi);
    }

    void initThreatGrid() {
        threatW = std::clamp(int(std::ceil(std::max(0.0f, mapW) / THREAT_CELL)), 1, 512);
        threatH = std::clamp(int(std::ceil(std::max(0.0f, mapH) / THREAT_CELL)), 1, 512);
        threatMap.assign(size_t(threatW) * size_t(threatH), 0.0f);
        coverMap.assign(size_t(threatW) * size_t(threatH), 0.0f);
        ownHeldField.assign(size_t(threatW) * size_t(threatH), 0.0f);
        allyHeldField.assign(size_t(threatW) * size_t(threatH), 0.0f);
    }

    void updateThreatGrid() {
        if (threatMap.empty()) initThreatGrid();
        // About 8-10 seconds of memory at one tick per second.
        for (float& v : threatMap) {
            v *= 0.84f;
            if (v < 1.0f) v = 0.0f;
        }
        auto addThreatCell = [&](float ex, float ez, float w) {
            int cx = int(ex / THREAT_CELL);
            int cz = int(ez / THREAT_CELL);
            if (cx < 0 || cz < 0 || cx >= threatW || cz >= threatH) return;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int nx = cx + dx, nz = cz + dz;
                    if (nx < 0 || nz < 0 || nx >= threatW || nz >= threatH) continue;
                    float fall = (dx == 0 && dz == 0) ? 1.0f : 0.35f;
                    float& cell = threatMap[size_t(nz) * size_t(threatW) + size_t(nx)];
                    cell = std::min(5000.0f, cell + w * fall);
                }
            }
        };
        std::unordered_set<int> visibleIds;
        for (const EnemyInfo& e : enemies) {
            visibleIds.insert(e.id);
            addThreatCell(e.x, e.z, std::max(10.0f, e.power));
        }
        // Remembered mobile groups not currently in LOS keep a decaying
        // threat contribution on the grid instead of vanishing at sight loss.
        for (const MobileMemory& m : enemyMobileMemory) {
            if (visibleIds.count(m.id)) continue;
            int age = frame - m.frame;
            if (age < 0 || age > 1800) continue;
            float w = std::max(10.0f, m.power) * (1.0f - float(age) / 1800.0f) * 0.45f;
            addThreatCell(m.x, m.z, w);
        }
        if (coverMap.size() != threatMap.size()) coverMap.assign(threatMap.size(), 0.0f);
        for (float& cv : coverMap) {
            cv *= 0.90f;
            if (cv < 0.02f) cv = 0.0f;
        }
        // Own influence/cover field: static defences, radars and shield/AA
        // coverage project protective strength on nearby cells.
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            auto dit = defs.find(u.def);
            if (dit == defs.end()) continue;
            const DefInfo& d = dit->second;
            bool defends = d.canAttack && d.speed <= 1.0f;
            bool senses = d.radarRadius > 1.0f;
            if (!defends && !senses) continue;
            float radius = defends ? std::clamp(d.weaponRange > 60.0f ? d.weaponRange : 360.0f,
                                                260.0f, 760.0f)
                                   : std::clamp(d.radarRadius * 0.65f, 320.0f, 850.0f);
            float w = defends ? std::clamp(std::max(24.0f, d.dps) / 80.0f, 0.35f, 1.8f)
                              : 0.25f;
            int cx = int(u.x / THREAT_CELL), cz = int(u.z / THREAT_CELL);
            int cr = std::max(1, int(radius / THREAT_CELL));
            for (int dz = -cr; dz <= cr; ++dz) {
                for (int dx = -cr; dx <= cr; ++dx) {
                    int nx = cx + dx, nz = cz + dz;
                    if (nx < 0 || nz < 0 || nx >= threatW || nz >= threatH) continue;
                    float px = (float(nx) + 0.5f) * THREAT_CELL;
                    float pz = (float(nz) + 0.5f) * THREAT_CELL;
                    float dist = dist2D(px, pz, u.x, u.z);
                    if (dist > radius) continue;
                    float fall = 1.0f - dist / radius;
                    float& cell = coverMap[size_t(nz) * size_t(threatW) + size_t(nx)];
                    cell = std::min(3.0f, cell + w * fall * 0.55f);
                }
            }
        }
        if (frame - lastFieldsLogFrame >= 900) {
            lastFieldsLogFrame = frame;
            float th = threatAt(home[0], home[2]);
            float cv = coverAt(home[0], home[2]);
            char flbuf[170];
            std::snprintf(flbuf, sizeof(flbuf),
                          "fields: threatHome=%.0f coverHome=%.2f coverCells=%d",
                          th, cv, int(coverMap.size()));
            log(flbuf);
        }
    }

    float threatAt(float x, float z) const {
        if (threatMap.empty()) return 0.0f;
        int cx = int(x / THREAT_CELL);
        int cz = int(z / THREAT_CELL);
        if (cx < 0 || cz < 0 || cx >= threatW || cz >= threatH) return 0.0f;
        return threatMap[size_t(cz) * size_t(threatW) + size_t(cx)];
    }

    float coverAt(float x, float z) const {
        if (coverMap.empty()) return 0.0f;
        int cx = int(x / THREAT_CELL);
        int cz = int(z / THREAT_CELL);
        if (cx < 0 || cz < 0 || cx >= threatW || cz >= threatH) return 0.0f;
        return coverMap[size_t(cz) * size_t(threatW) + size_t(cx)];
    }

    float effectiveThreatAt(float x, float z) const {
        float t = threatAt(x, z);
        return t / (1.0f + std::min(1.0f, coverAt(x, z)) * 0.45f);
    }

    void addThreatPulse(float x, float z, float value) {
        if (threatMap.empty()) initThreatGrid();
        if (value <= 0.0f) return;
        int cx = int(x / THREAT_CELL);
        int cz = int(z / THREAT_CELL);
        if (cx < 0 || cz < 0 || cx >= threatW || cz >= threatH) return;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                int nx = cx + dx, nz = cz + dz;
                if (nx < 0 || nz < 0 || nx >= threatW || nz >= threatH) continue;
                float fall = (dx == 0 && dz == 0) ? 1.0f : 0.35f;
                float& cell = threatMap[size_t(nz) * size_t(threatW) + size_t(nx)];
                cell = std::min(6000.0f, cell + value * fall);
            }
        }
    }

    // Remember destroyed own buildings so defence refills the hole and
    // extractor claims revisit lost spots. Intentional reclaim orders are
    // excluded. A threat pulse marks the attack location for a short while.
    void updateStructureMemory() {
        for (auto it = selfReclaimedBuildings.begin();
             it != selfReclaimedBuildings.end();) {
            if (frame - it->second > 1800) it = selfReclaimedBuildings.erase(it);
            else ++it;
        }
        std::unordered_map<int, TrackedBuilding> current;
        current.reserve(ownUnits.size());
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            auto dit = defs.find(u.def);
            if (dit == defs.end() || dit->second.speed > 1.0f) continue;
            if (dit->second.costMetal < 25.0f) continue;
            current.emplace(u.id, TrackedBuilding{u.def, u.x, u.z});
        }
        for (const auto& kv : trackedBuildings) {
            if (current.find(kv.first) != current.end()) continue;
            auto sit = selfReclaimedBuildings.find(kv.first);
            if (sit != selfReclaimedBuildings.end()) {
                selfReclaimedBuildings.erase(sit);
                continue;
            }
            auto dit = defs.find(kv.second.defId);
            if (dit == defs.end() || dit->second.costMetal < 25.0f) continue;
            const DefInfo& d = dit->second;
            bool duplicate = false;
            for (const LostStructure& ls : lostStructures) {
                if (ls.defId == kv.second.defId && frame - ls.frame < 600 &&
                    dist2D(ls.x, ls.z, kv.second.x, kv.second.z) < 120.0f) {
                    duplicate = true; break;
                }
            }
            if (!duplicate) {
                statsStructureLosses++;
                if (d.extractsMetal > 0.01f || contains(d.lowerName, "mex")) {
                    float bestD = 1e30f; int bestI = -1;
                    for (int si = 0; si < int(metalSpotsByHome.size()); ++si) {
                        int idx = metalSpotsByHome[si];
                        float ds = dist2D(kv.second.x, kv.second.z, spotX(idx), spotZ(idx));
                        if (ds < bestD) { bestD = ds; bestI = si; }
                    }
                    if (bestI >= 0 && bestD < 180.0f &&
                        bestI < int(spotHeat.size()) &&
                        bestI < int(spotLostFrame.size())) {
                        spotHeat[bestI] = std::min(4.0f, spotHeat[bestI] + 1.0f);
                        spotLostFrame[bestI] = frame;
                    }
                }
                lostStructures.push_back({kv.second.defId, kv.second.x, kv.second.z, frame});
                noteAttackOrigin(kv.second.x, kv.second.z,
                                 std::clamp(d.costMetal / 400.0f, 0.6f, 2.0f));
                addThreatPulse(kv.second.x, kv.second.z,
                               std::max(350.0f, d.costMetal * 0.8f));
                char slbuf[180];
                std::snprintf(slbuf, sizeof(slbuf),
                              "structure lost: %s at (%.0f,%.0f)",
                              defName(kv.second.defId).c_str(),
                              kv.second.x, kv.second.z);
                log(slbuf);
                if (lostStructures.size() > 64) {
                    lostStructures.erase(lostStructures.begin(),
                                         lostStructures.begin() +
                                             int(lostStructures.size() - 64));
                }
            }
        }
        while (!lostStructures.empty() &&
               frame - lostStructures.front().frame > 5400) {
            lostStructures.erase(lostStructures.begin());
        }
        while (!attackOrigins.empty() &&
               frame - attackOrigins.front().frame > 5400) {
            attackOrigins.erase(attackOrigins.begin());
        }
        trackedBuildings = std::move(current);
    }

    void noteAttackOrigin(float x, float z, float weight) {
        for (AttackOrigin& o : attackOrigins) {
            if (dist2D(o.x, o.z, x, z) < 250.0f) {
                o.x = x; o.z = z;
                o.frame = frame;
                o.weight = std::max(o.weight, weight);
                return;
            }
        }
        attackOrigins.push_back({x, z, weight, frame});
        if (attackOrigins.size() > 32) attackOrigins.erase(attackOrigins.begin());
    }

    float attackOriginBonus(float x, float z, float radius) const {
        float best = 0.0f;
        for (const AttackOrigin& o : attackOrigins) {
            int age = frame - o.frame;
            if (age < 0 || age > 5400) continue;
            if (dist2D(o.x, o.z, x, z) > radius) continue;
            float rec = 1.0f - std::clamp(float(age) / 5400.0f, 0.0f, 1.0f);
            best = std::max(best, o.weight * rec);
        }
        return best;
    }

    void updateFrontGeometry() {
        // Rebuild allied defence clusters every call (cheap).
        allyDefenseClusters.clear();
        for (const AllyStructureInfo& a : allyStructureInfo) {
            if (!a.isDefense) continue;
            int found = -1;
            for (int i = 0; i < int(allyDefenseClusters.size()); ++i) {
                if (dist2D(allyDefenseClusters[i].x, allyDefenseClusters[i].z,
                           a.x, a.z) < 750.0f) { found = i; break; }
            }
            if (found < 0) {
                AllyDefenseCluster c; c.x = a.x; c.z = a.z;
                c.towers = 1;
                auto dit = defs.find(a.defId);
                if (dit != defs.end() &&
                    (dit->second.aaDps > 0.01f ||
                     dit->second.role == UnitRole::AntiAir)) c.aa = 1;
                allyDefenseClusters.push_back(c);
            } else {
                AllyDefenseCluster& c = allyDefenseClusters[size_t(found)];
                c.towers++;
                auto dit = defs.find(a.defId);
                if (dit != defs.end() &&
                    (dit->second.aaDps > 0.01f ||
                     dit->second.role == UnitRole::AntiAir)) c.aa++;
            }
        }
        {
            int n = threatW * threatH;
            if (int(ownHeldField.size()) != n) ownHeldField.assign(size_t(n), 0.0f);
            if (int(allyHeldField.size()) != n) allyHeldField.assign(size_t(n), 0.0f);
            for (float& v : ownHeldField) v *= 0.985f;
            for (float& v : allyHeldField) v *= 0.985f;
            auto stamp = [&](std::vector<float>& field, float x, float z, float w) {
                int cx = int(x / THREAT_CELL), cz = int(z / THREAT_CELL);
                for (int dz = -1; dz <= 1; ++dz)
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx = cx + dx, nz = cz + dz;
                        if (nx < 0 || nz < 0 || nx >= threatW || nz >= threatH) continue;
                        float& c = field[size_t(nz) * size_t(threatW) + size_t(nx)];
                        c = std::min(4.0f, c + w * ((dx == 0 && dz == 0) ? 1.0f : 0.45f));
                    }
            };
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || u.isMobileBuilder) continue;
                stamp(ownHeldField, u.x, u.z, 1.0f);
            }
            for (const AllyStructureInfo& a : allyStructureInfo)
                stamp(allyHeldField, a.x, a.z, 1.0f);
        }
        if (frame - frontAnchorFrame < 150 && frontAnchorValid) return;
        frontAnchorFrame = frame;
        if (!homeSet || mapW <= 0.0f || mapH <= 0.0f) return;

        // Team centre from our own static buildings and observed allies.
        float cx = 0.0f, cz = 0.0f, cw = 0.0f;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || u.isMobileBuilder) continue;
            cx += u.x; cz += u.z; cw += 1.0f;
        }
        for (const AllyStructureInfo& a : allyStructureInfo) {
            cx += a.x; cz += a.z; cw += 1.0f;
        }
        if (cw < 1.0f) { cx = home[0]; cz = home[2]; cw = 1.0f; }
        cx /= cw; cz /= cw;

        // Enemy centre: visible units/structures, fallback to mirrored base.
        float ex = enemyBase[0], ez = enemyBase[2], ew = 0.25f;
        bool haveEnemy = false;
        for (const EnemyInfo& e : enemies) {
            if (e.radarOnly) continue;
            ex += e.x * 1.0f; ez += e.z * 1.0f; ew += 1.0f;
            haveEnemy = true;
        }
        if (!haveEnemy) {
            ex = enemyBase[0]; ez = enemyBase[2]; ew = 1.0f;
        } else { ex /= ew; ez /= ew; }
        // Remembered enemy structure centre supplements live contact.
        float mx = 0.0f, mz = 0.0f; int mc = 0;
        for (const EnemyStructureMemory& m : enemyStructureMemory) {
            if (frame - m.frame > 3600) continue;
            mx += m.x; mz += m.z; mc++;
        }
        if (mc > 0) { ex = (ex + mx / float(mc)) * 0.5f; ez = (ez + mz / float(mc)) * 0.5f; }

        // Allied mobile gathering point, if any: use it as a candidate so the
        // army naturally joins the team's forward gathering point.
        float alx = 0.0f, alz = 0.0f; int alc = int(allyArmyPoints.size());
        for (const auto& p : allyArmyPoints) { alx += p.first; alz += p.second; }
        if (alc > 0) { alx /= float(alc); alz /= float(alc); }

        struct FrontCand { float x, z, score; int type; };
        std::vector<FrontCand> cands;
        auto addCand = [&](float x, float z, int type, float bonus) {
            if (x < 420.0f || z < 420.0f || x > mapW - 420.0f || z > mapH - 420.0f)
                return;
            int gx = int(x / THREAT_CELL), gz = int(z / THREAT_CELL);
            float held = 0.0f;
            if (gx >= 0 && gz >= 0 && gx < threatW && gz < threatH &&
                int(ownHeldField.size()) == threatW * threatH) {
                size_t idx = size_t(gz) * size_t(threatW) + size_t(gx);
                held = std::min(2.0f, ownHeldField[idx] + allyHeldField[idx]);
            }
            float th = threatAt(x, z);
            float dCenter = dist2D(x, z, mapW * 0.5f, mapH * 0.5f);
            float dHome = dist2D(x, z, home[0], home[2]);
            if (dHome < 900.0f) return; // keep staging outside the base
            if (!isUnitOpenGround(x, z, 80.0f, 55.0f)) return;
            float score = bonus + std::min(320.0f, held * 150.0f) -
                          std::min(500.0f, th * 0.18f) -
                          std::min(260.0f, dCenter * 0.035f) +
                          std::min(180.0f, dHome * 0.018f);
            cands.push_back({x, z, score, type});
        };
        addCand(mapW * 0.5f, mapH * 0.5f, 0, 520.0f);
        addCand((cx + ex) * 0.5f, (cz + ez) * 0.5f, 1, 480.0f);
        addCand(home[0] + (ex - home[0]) * 0.42f,
                home[2] + (ez - home[2]) * 0.42f, 1, 430.0f);
        if (alc > 0)
            addCand(alx + (ex - alx) * 0.15f, alz + (ez - alz) * 0.15f, 2, 500.0f);
        // Forward axis points: prefer a narrow walkable passage (choke).
        for (float f : {0.34f, 0.45f, 0.56f}) {
            float px = home[0] + (ex - home[0]) * f;
            float pz = home[2] + (ez - home[2]) * f;
            if (px < 420.0f || pz < 420.0f || px > mapW - 420.0f || pz > mapH - 420.0f)
                continue;
            if (!isUnitOpenGround(px, pz, 70.0f, 50.0f)) continue;
            int blocked = 0;
            for (int k = 0; k < 12; ++k) {
                float a = 2.0f * PI * float(k) / 12.0f;
                if (!isUnitOpenGround(px + std::cos(a) * 260.0f,
                                      pz + std::sin(a) * 260.0f, 50.0f, 60.0f))
                    blocked++;
            }
            float choke = (blocked >= 3 && blocked <= 8)
                              ? 80.0f + float(blocked - 3) * 25.0f : 0.0f;
            addCand(px, pz, 2, 360.0f + choke);
        }
        // Prefer a front ally's defensive position if they stand between us and
        // the enemy: fortify/fight alongside their point.
        for (const AllyDefenseCluster& c : allyDefenseClusters) {
            float dAllyEnemy = dist2D(c.x, c.z, ex, ez);
            float dHomeEnemy = dist2D(home[0], home[2], ex, ez);
            if (dAllyEnemy < dHomeEnemy)
                addCand(c.x + (ex - c.x) * 0.12f, c.z + (ez - c.z) * 0.12f,
                        3, 410.0f + std::min(160.0f, float(c.towers) * 25.0f));
        }
        if (cands.empty()) {
            // Keep the safe base rally as fallback until an open front point exists.
            if (!frontAnchorValid) return;
        } else {
            FrontCand best = cands[0];
            for (const FrontCand& c : cands)
                if (c.score > best.score) best = c;
            if (!frontAnchorValid ||
                dist2D(best.x, best.z, frontAnchor[0], frontAnchor[1]) > 520.0f ||
                frame - frontAnchorFrame >= 900) {
                frontAnchor[0] = best.x; frontAnchor[1] = best.z;
                frontAnchorType = best.type;
                frontAnchorValid = true;
            }
            frontAnchor[2] = cb->Map_getElevationAt
                                 ? cb->Map_getElevationAt(aiId, frontAnchor[0], frontAnchor[1])
                                 : home[1];
        }
        if (frame - lastFrontLogFrame >= 900) {
            lastFrontLogFrame = frame;
            char fbuf[240];
            const char* tn = frontAnchorType == 0 ? "center" :
                             (frontAnchorType == 1 ? "midpoint" :
                              (frontAnchorType == 2 ? "choke" : "allyfront"));
            std::snprintf(fbuf, sizeof(fbuf),
                          "front: anchor=(%.0f,%.0f) type=%s teamCenter=(%.0f,%.0f) enemyCenter=(%.0f,%.0f) allyDefClusters=%d allyArmy=%d",
                          frontAnchor[0], frontAnchor[1], tn, cx, cz, ex, ez,
                          int(allyDefenseClusters.size()), int(allyArmyPoints.size()));
            log(fbuf);
        }
    }

    void refreshVisionMaps() {
        lastVisionMapFrame = frame;
        auto load = [&](auto getter, auto mipGetter, VisionMapCache& cache) {
            cache.valid = false;
            cache.values.clear();
            cache.w = cache.h = cache.mip = 0;
            if (!getter) return;
            int n = getter(aiId, nullptr, 0);
            if (n <= 0 || n > 4000000) return;
            int mip = mipGetter ? std::clamp(mipGetter(aiId), 0, 20) : 0;
            int sqW = std::max(1, int(std::lround(std::max(0.0f, mapW) / 8.0f)));
            int sqH = std::max(1, int(std::lround(std::max(0.0f, mapH) / 8.0f)));
            int w = std::max(1, sqW >> mip);
            int h = std::max(1, sqH >> mip);
            if (1LL * w * h != 1LL * n) return;
            cache.values.resize(size_t(n));
            int got = getter(aiId, cache.values.data(), n);
            if (got <= 0) { cache.values.clear(); return; }
            cache.values.resize(size_t(std::clamp(got, 0, n)));
            cache.w = w; cache.h = h; cache.mip = mip;
            cache.valid = (int(cache.values.size()) == w * h);
        };
        load(cb->Map_getLosMap, cb->Mod_getLosMipLevel, losMapCache);
        load(cb->Map_getRadarMap, cb->Mod_getRadarMipLevel, radarMapCache);
    }

    bool sampleVisionMap(const VisionMapCache& cache, float x, float z) const {
        if (!cache.valid || cache.w <= 0 || cache.h <= 0) return false;
        int sqx = int(std::floor(x / 8.0f));
        int sqz = int(std::floor(z / 8.0f));
        int cx = sqx >> cache.mip;
        int cz = sqz >> cache.mip;
        if (cx < 0 || cz < 0 || cx >= cache.w || cz >= cache.h) return false;
        return cache.values[size_t(cz) * size_t(cache.w) + size_t(cx)] > 0;
    }

    void classifyContact(float x, float z, bool isAir, bool& seenLos, bool& radarOnly) const {
        seenLos = true;
        radarOnly = false;
        if (isAir) return;
        bool haveLos = losMapCache.valid;
        bool haveRadar = radarMapCache.valid;
        if (!haveLos && !haveRadar) return;
        bool inLos = haveLos && sampleVisionMap(losMapCache, x, z);
        bool inRadar = haveRadar && sampleVisionMap(radarMapCache, x, z);
        if (inLos) {
            seenLos = true;
            radarOnly = false;
        } else if (inRadar) {
            seenLos = false;
            radarOnly = true;
        } else {
            seenLos = true;
            radarOnly = false;
        }
    }

    void updateEnemyStructureMemory() {
        if (losMapCache.valid) {
            std::unordered_set<int> visIds;
            for (const EnemyInfo& e : enemies) visIds.insert(e.id);
            for (auto it = enemyStructureMemory.begin();
                 it != enemyStructureMemory.end();) {
                if (frame - it->frame > 5400) { it = enemyStructureMemory.erase(it); continue; }
                // Our line of sight currently covers the remembered position
                // and nothing of theirs stands there: the structure is gone.
                if (!visIds.count(it->id) && it->frame < frame &&
                    sampleVisionMap(losMapCache, it->x, it->z)) {
                    bool otherNear = false;
                    for (const EnemyInfo& e : enemies) {
                        if (dist2D(e.x, e.z, it->x, it->z) < 130.0f) {
                            otherNear = true; break;
                        }
                    }
                    if (!otherNear) { it = enemyStructureMemory.erase(it); continue; }
                }
                ++it;
            }
        } else {
            for (auto it = enemyStructureMemory.begin();
                 it != enemyStructureMemory.end();) {
                if (frame - it->frame > 5400) it = enemyStructureMemory.erase(it);
                else ++it;
            }
        }
        for (const EnemyInfo& e : enemies) {
            auto dit = defs.find(e.def);
            if (dit == defs.end()) continue;
            const DefInfo& d = dit->second;
            if (e.isAir || e.isConstructor || d.costMetal < 25.0f) continue;
            bool structure = (d.speed <= 1.0f || e.isEconomy || e.isExtractor);
            if (!structure) continue;
            bool found = false;
            for (EnemyStructureMemory& m : enemyStructureMemory) {
                if (m.id != e.id) continue;
                m.defId = e.def; m.x = e.x; m.z = e.z;
                m.frame = frame;
                m.radarOnly = e.radarOnly;
                found = true;
                break;
            }
            if (!found) {
                enemyStructureMemory.push_back({e.id, e.def, e.x, e.z, frame, e.radarOnly});
                if (enemyStructureMemory.size() > 96) {
                    enemyStructureMemory.erase(enemyStructureMemory.begin(),
                                               enemyStructureMemory.begin() +
                                                   int(enemyStructureMemory.size() - 96));
                }
            }
        }
    }

    void updateEnemyMobileMemory() {
        for (const EnemyInfo& e : enemies) {
            if (e.radarOnly) continue;
            bool mobile = false;
            auto dit = defs.find(e.def);
            if (dit != defs.end()) mobile = dit->second.speed > 1.0f && !e.isExtractor;
            if (!mobile && !e.isConstructor && !e.isAir) continue;
            bool found = false;
            for (MobileMemory& m : enemyMobileMemory) {
                if (m.id != e.id) continue;
                if (m.frame > 0 && frame > m.frame) {
                    float dt = float(frame - m.frame) / 30.0f;
                    if (dt > 0.05f) {
                        float nvx = (e.x - m.x) / dt;
                        float nvz = (e.z - m.z) / dt;
                        float sp = std::sqrt(nvx * nvx + nvz * nvz);
                        float maxSp = 90.0f;
                        if (sp > maxSp) { nvx *= maxSp / sp; nvz *= maxSp / sp; }
                        m.vx = m.vx * 0.35f + nvx * 0.65f;
                        m.vz = m.vz * 0.35f + nvz * 0.65f;
                    }
                }
                m.defId = e.def; m.x = e.x; m.z = e.z; m.power = e.power;
                m.frame = frame; m.isAir = e.isAir;
                m.isEconomy = e.isEconomy; m.isConstructor = e.isConstructor;
                m.isExtractor = e.isExtractor; m.role = e.role;
                m.lastVisibleFrame = frame;
                found = true;
                break;
            }
            if (!found) {
                enemyMobileMemory.push_back({e.id, e.def, e.x, e.z, e.power,
                                             frame, e.isAir, e.isEconomy,
                                             e.isConstructor, e.isExtractor, e.role});
                if (enemyMobileMemory.size() > 160) {
                    enemyMobileMemory.erase(
                        enemyMobileMemory.begin(),
                        enemyMobileMemory.begin() +
                            int(enemyMobileMemory.size() - 160));
                }
            }
        }
        for (auto it = enemyMobileMemory.begin(); it != enemyMobileMemory.end();) {
            if (frame - it->frame > 3600) it = enemyMobileMemory.erase(it);
            else ++it;
        }
    }

    int rememberedEnemyAirCount() const {
        int n = 0;
        for (const MobileMemory& m : enemyMobileMemory) {
            if (!m.isAir || m.isConstructor || frame - m.frame > 2400)
                continue;
            bool visibleNow = false;
            for (const EnemyInfo& e : enemies) {
                if (e.id == m.id) { visibleNow = true; break; }
            }
            if (!visibleNow) n++;
        }
        return n;
    }

    // Expected travel time (seconds) for the fastest remembered/visible
    // enemy combat force to reach a point. Used by defense placement and
    // outer-extractor priority; returns 1e9 when no enemy is known.
    float enemyArrivalTimeAt(float x, float z) const {
        float best = 1e9f;
        auto consider = [&](const EnemyInfo& e) { (void)e; };
        (void)consider;
        for (const EnemyInfo& e : enemies) {
            if (e.isAir || e.isEconomy || e.isConstructor || e.isExtractor) continue;
            auto dit = defs.find(e.def);
            if (dit == defs.end() || dit->second.speed <= 1.0f) continue;
            if (!dit->second.canAttack) continue;
            float t = dist2D(e.x, e.z, x, z) / std::max(8.0f, dit->second.speed);
            if (t < best) best = t;
        }
        for (const MobileMemory& m : enemyMobileMemory) {
            if (m.isAir || m.isEconomy || m.isConstructor || m.isExtractor) continue;
            int ageFrames = std::max(0, frame - m.frame);
            if (ageFrames > 2400) continue;
            auto dit = defs.find(m.defId);
            if (dit == defs.end() || dit->second.speed <= 1.0f ||
                !dit->second.canAttack) continue;
            float ageSec = float(ageFrames) / 30.0f;
            float predX = clampMapX(m.x + m.vx * std::min(ageSec, 8.0f) * 0.5f, 80.0f);
            float predZ = clampMapZ(m.z + m.vz * std::min(ageSec, 8.0f) * 0.5f, 80.0f);
            float t = dist2D(predX, predZ, x, z) / std::max(8.0f, dit->second.speed) +
                      ageSec * 0.35f;
            if (t < best) best = t;
        }
        return best;
    }

    const EnemyStructureMemory* bestRememberedEnemyStructure(float fromX, float fromZ) const {
        if (enemyStructureMemory.empty()) return nullptr;
        const EnemyStructureMemory* best = nullptr;
        float bestScore = 1e30f;
        for (const EnemyStructureMemory& m : enemyStructureMemory) {
            auto dit = defs.find(m.defId);
            if (dit == defs.end()) continue;
            const DefInfo& d = dit->second;
            float score = dist2D(fromX, fromZ, m.x, m.z);
            if (m.radarOnly) score += 180.0f;
            if (d.extractsMetal > 0.01f) score -= 420.0f;
            if (d.energyMake > 0.01f || d.energyUpkeep < -0.01f) score -= 260.0f;
            if (isManufacturingDef(m.defId)) score -= 360.0f;
            if (d.radarRadius > 0.01f || d.jammerRadius > 0.01f) score -= 120.0f;
            if (d.shieldRadius > 1.0f) score -= 300.0f;
            // Avoid sending scouts/raiders back to remembered targets that
            // are still sitting inside a strong threat-memory cluster.
            score += std::min(1400.0f, threatAt(m.x, m.z) * 0.8f);
            score += (frame - m.frame) * 0.025f;
            if (score < bestScore) { bestScore = score; best = &m; }
        }
        return best;
    }

    // Strongest remembered threat direction around our base. Returns a world
    // point roughly in the direction attackers came from, or false if quiet.
    bool isStaticEconomyDef(int defId) const {
        auto dit = defs.find(defId);
        if (dit == defs.end()) return false;
        const DefInfo& d = dit->second;
        if (d.speed > 1.0f || d.costMetal < 20.0f) return false;
        const std::string& ln = d.lowerName;
        return d.extractsMetal > 0.01f || d.energyMake > 0.01f ||
               d.energyUpkeep < -0.01f || d.windGen > 0.01f ||
               isManufacturingDef(defId) ||
               contains(ln, "makr") || contains(ln, "mmkr") ||
               contains(ln, "solar") || contains(ln, "fus") ||
               contains(ln, "radar") || contains(ln, "rad");
    }

    float staticEconomyValue(int defId, bool fromMemory) const {
        auto dit = defs.find(defId);
        if (dit == defs.end()) return 0.0f;
        const DefInfo& d = dit->second;
        if (!isStaticEconomyDef(defId)) return 0.0f;
        float v = std::max(30.0f, d.costMetal);
        const std::string& ln = d.lowerName;
        if (d.extractsMetal > 0.01f) v *= 1.25f;
        if (d.energyMake > 0.01f || d.energyUpkeep < -0.01f ||
            d.windGen > 0.01f) v *= 1.35f;
        if (contains(ln, "fus")) v *= 1.65f;
        if (contains(ln, "makr") || contains(ln, "mmkr")) v *= 1.55f;
        if (isManufacturingDef(defId)) v *= 1.25f;
        if (contains(ln, "rad")) v *= 0.45f;
        if (contains(ln, "nano")) v *= 0.45f;
        if (fromMemory) v *= 0.80f;
        return v;
    }

    bool threatDirection(float& tx, float& tz) const {
        if (threatMap.empty()) return false;
        float best = 50.0f;
        float bx = 0.0f, bz = 0.0f;
        for (int z = 0; z < threatH; ++z) {
            for (int x = 0; x < threatW; ++x) {
                float v = threatMap[size_t(z) * size_t(threatW) + size_t(x)];
                if (v <= best) continue;
                float px = (float(x) + 0.5f) * THREAT_CELL;
                float pz = (float(z) + 0.5f) * THREAT_CELL;
                float d = dist2D(px, pz, home[0], home[2]);
                if (d > 4200.0f) continue;
                best = v;
                bx = px; bz = pz;
            }
        }
        if (best <= 50.0f) return false;
        tx = bx; tz = bz;
        return true;
    }

    int countEnemyAirNear(float x, float z, float radius) const {
        int c = 0;
        for (const EnemyInfo& e : enemies) {
            if (e.isAir && dist2D(e.x, e.z, x, z) <= radius) c++;
        }
        return c;
    }

    int enemyAAseenCount() const {
        int c = 0;
        for (const EnemyInfo& e : enemies) {
            auto dit = defs.find(e.def);
            if (dit == defs.end()) continue;
            if (dit->second.aaDps > 0.01f ||
                dit->second.role == UnitRole::AntiAir) c++;
        }
        return c;
    }

    int countEnemyAir() const {
        int c = 0;
        for (const EnemyInfo& e : enemies) if (e.isAir) c++;
        return c;
    }

    float structureMatchRadius(int defId) const {
        if (defs.find(defId) == defs.end()) return 24.0f;
        // Pending positions are exact snapped build cells, so a tight match
        // radius is enough; keeping it below the lattice pitch prevents a
        // neighbouring same-def building from satisfying this task.
        return std::clamp(footprintHalfDiagonal(defId) * 0.95f, 24.0f, 120.0f);
    }

    void noteActiveBuildSite(int defId, float x, float z) {
        for (auto& s : activeBuildSites) {
            if (s.defId == defId && dist2D(s.x, s.z, x, z) < 60.0f) return;
        }
        activeBuildSites.push_back({defId, x, z});
    }

    bool structureExistsNear(int defId, float x, float z, float radius) const {
        std::vector<int> ids;
        ownUnitGrid.query(x, z, radius, ids);
        for (int idx : ids) {
            if (idx < 0 || idx >= int(ownUnits.size())) continue;
            const UnitInfo& u = ownUnits[idx];
            if (u.def == defId && dist2D(u.x, u.z, x, z) < radius) return true;
        }
        return false;
    }

    // BAR temporarily marks nanoframes neutral until ~5% built progress;
    // getFriendlyUnits() hides neutral units. Detect them separately so a
    // pending task is kept alive (counted) instead of being dropped and
    // duplicated while the nanoframe is still hidden.
    bool neutralNanoframeNear(int defId, float x, float z, float radius,
                              bool anyExtractor = false) const {
        if (neutralUnitsCacheValid) {
            for (const NeutralUnitInfo& nu : neutralUnitsCache) {
                bool match = (nu.def == defId);
                if (!match && anyExtractor) {
                    auto dit = defs.find(nu.def);
                    if (dit != defs.end()) {
                        const DefInfo& nd = dit->second;
                        match = nd.extractsMetal > 0.01f ||
                                contains(nd.lowerName, "mex") ||
                                contains(nd.lowerName, "moho");
                    }
                }
                if (match && dist2D(nu.x, nu.z, x, z) < radius) return true;
            }
            return false;
        }
        if (!cb->getNeutralUnitsIn || !cb->Unit_getDef || !cb->Unit_getPos) return false;
        float pos[3] = {x, cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, x, z) : 0.0f, z};
        int ids[64];
        int n = cb->getNeutralUnitsIn(aiId, pos, radius, false, ids, 64);
        n = std::clamp(n, 0, 64);
        for (int i = 0; i < n; ++i) {
            int ndef = unitDefOf(ids[i]);
            bool match = (ndef == defId);
            if (!match && anyExtractor) {
                auto dit = defs.find(ndef);
                if (dit != defs.end()) {
                    const DefInfo& nd = dit->second;
                    match = nd.extractsMetal > 0.01f || contains(nd.lowerName, "mex") ||
                            contains(nd.lowerName, "moho");
                }
            }
            if (!match) continue;
            float upos[3] = {0, 0, 0};
            cb->Unit_getPos(aiId, ids[i], upos);
            if (dist2D(upos[0], upos[2], x, z) < radius) return true;
        }
        return false;
    }

    void appendUnitList(std::string& out, const char* tag, const int* ids, int n,
                        float tx, float tz) const {
        out += " ";
        out += tag;
        out += "=[";
        int shown = 0;
        for (int i = 0; i < n && shown < 8; ++i) {
            int id = ids[i];
            int def = unitDefOf(id);
            float pos[3] = {0, 0, 0};
            if (cb->Unit_getPos) cb->Unit_getPos(aiId, id, pos);
            int cmds = cb->Unit_getCurrentCommands ? cb->Unit_getCurrentCommands(aiId, id) : 0;
            bool bb = cb->Unit_isBeingBuilt ? cb->Unit_isBeingBuilt(aiId, id) : false;
            bool st = cb->Unit_isParalyzed ? cb->Unit_isParalyzed(aiId, id) : false;
            int teamId = cb->Unit_getTeam ? unitTeamOf(id) : -1;
            float prog = cb->Unit_getBuildProgress ? cb->Unit_getBuildProgress(aiId, id) : 0.0f;
            char item[192];
            std::snprintf(item, sizeof(item), "%s#%d(%d)t=%d d=%.0f c=%d b=%d p=%.2f s=%d ",
                          defName(def).c_str(), id, def, teamId, dist2D(pos[0], pos[2], tx, tz),
                          cmds, int(bb), prog, int(st));
            out += item;
            shown++;
        }
        if (shown == 0) out += "none";
        out += "]";
    }

    void logRoster(const char* tag) const {
        std::string msg = std::string(tag) + " units=" + std::to_string(ownUnits.size());
        for (const UnitInfo& u : ownUnits) {
            char item[160];
            std::snprintf(item, sizeof(item), " %s#%d(%d)@(%.0f,%.0f)c=%d%s%s%s",
                          defName(u.def).c_str(), u.id, u.def, u.x, u.z, u.commands,
                          u.beingBuilt ? "B" : "", u.stunned ? "S" : "",
                          u.isMobileBuilder ? "M" : "");
            msg += item;
        }
        log(msg);
    }

    // Central small site registry adapter: every builder task is admitted
    // through here so duplicate requests on the same building/spots collapse,
    // unowned requests can be adopted, and lifecycle transitions are counted.
    bool queueSite(int defId, float x, float z, int /*reqFrame*/, int spotIndex, int kind, int builderId) {
        float r = std::max(structureMatchRadius(defId) * 1.25f, 30.0f);
        for (Pending& p : pending) {
            if (p.defId != defId) continue;
            if (dist2D(p.x, p.z, x, z) > r) continue;
            sitesDedupeCount++;
            if (p.builderId < 0 && builderId >= 0) {
                p.builderId = builderId;
                p.frame = frame;
                sitesAdoptedCount++;
            }
            return true;
        }
        pending.push_back({defId, x, z, frame, spotIndex, kind, builderId});
        // Keep the per-tick expansion claim cache coherent for builders later
        // in the same tick so two idle builders never pick one open spot.
        if (spotIndex >= 0 && spotIndex < int(spotClaimedTick.size()))
            spotClaimedTick[size_t(spotIndex)] = 1;
        sitesCreatedCount++;
        if (frame - lastSiteLogFrame >= 180 || sitesCreatedCount <= 12) {
            lastSiteLogFrame = frame;
            char sb[200];
            std::snprintf(sb, sizeof(sb),
                          "site: new def=%s(%d) kind=%d at (%.0f,%.0f) spot=%d builder=%d created=%d dedupe=%d adopted=%d peeled=%d contested=%d",
                          defName(defId).c_str(), defId, kind, x, z, spotIndex,
                          builderId, sitesCreatedCount, sitesDedupeCount,
                          sitesAdoptedCount, sitesPeeledCount, sitesContestedCount);
            log(sb);
        }
        return true;
    }

    void cleanupPending() {
        // Drop per-unit bookkeeping for units that no longer exist so maps
        // keyed by transient unit IDs do not grow without bound in long games.
        if (workerRoles.size() > 512 || builderLastJobKind.size() > 512 ||
            factoryStopAt.size() > 128) {
            std::unordered_set<int> aliveIds;
            aliveIds.reserve(ownUnits.size());
            for (const UnitInfo& u : ownUnits) aliveIds.insert(u.id);
            for (auto it = workerRoles.begin(); it != workerRoles.end();)
                if (!aliveIds.count(it->first)) it = workerRoles.erase(it); else ++it;
            for (auto it = builderLastJobKind.begin(); it != builderLastJobKind.end();)
                if (!aliveIds.count(it->first)) it = builderLastJobKind.erase(it); else ++it;
            for (auto it = builderLastJobFrame.begin(); it != builderLastJobFrame.end();)
                if (!aliveIds.count(it->first)) it = builderLastJobFrame.erase(it); else ++it;
            for (auto it = factoryStopAt.begin(); it != factoryStopAt.end();)
                if (!aliveIds.count(it->first)) it = factoryStopAt.erase(it); else ++it;
        }
        // Retire persistent factory sent-order records once the unit appears
        // near its line or the order ages out; keeps cross-tick role/queue
        // accounting consistent even when the engine queue lags.
        std::unordered_set<unsigned long long> retiredPairThisTick;
        for (auto oit = sentFactoryOrders.begin(); oit != sentFactoryOrders.end();) {
            bool retired = false;
            const int age = frame - oit->frame;
            int maxAge = 900;
            auto sdit = defs.find(oit->defId);
            if (sdit != defs.end())
                maxAge = std::clamp(int(sdit->second.costMetal / 1.5f) + 240, 360, 3600);
            if (age > maxAge) retired = true;
            if (!retired) {
                bool factoryAlive = false;
                for (const UnitInfo& f : ownUnits) {
                    if (f.id == oit->factoryId) { factoryAlive = true; break; }
                }
                if (!factoryAlive) retired = true;
            }
            if (!retired && age > 5) {
                unsigned long long pairKey =
                    (static_cast<unsigned long long>(static_cast<unsigned int>(oit->factoryId)) << 32) |
                    static_cast<unsigned int>(oit->defId);
                if (retiredPairThisTick.count(pairKey)) {
                    ++oit;
                    continue;
                }
                for (const UnitInfo& u : ownUnits) {
                    if (u.def != oit->defId) continue;
                    if (dist2D(u.x, u.z, home[0], home[2]) > 2600.0f) continue;
                    bool nearFactory = false;
                    for (const UnitInfo& f : ownUnits) {
                        if (f.id != oit->factoryId) continue;
                        if (dist2D(u.x, u.z, f.x, f.z) < 220.0f) nearFactory = true;
                        break;
                    }
                    if (nearFactory) {
                        retired = true;
                        retiredPairThisTick.insert(pairKey);
                        break;
                    }
                }
            }
            if (retired) {
                sentOrdersRetiredCount++;
                oit = sentFactoryOrders.erase(oit);
            } else ++oit;
        }
        // Drop active-site records once the structure finishes or disappears.
        for (auto sit = activeBuildSites.begin(); sit != activeBuildSites.end();) {
            bool unfinished = false;
            float r = structureMatchRadius(sit->defId) * 2.0f;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt && u.def == sit->defId &&
                    dist2D(u.x, u.z, sit->x, sit->z) <= r) {
                    unfinished = true; break;
                }
            }
            if (unfinished) ++sit; else sit = activeBuildSites.erase(sit);
        }
        for (auto fit = failedSites.begin(); fit != failedSites.end();) {
            if (frame >= fit->untilFrame) fit = failedSites.erase(fit);
            else ++fit;
        }
        if (failedSiteReclaimFrame.size() > 256) {
            for (auto mit = failedSiteReclaimFrame.begin(); mit != failedSiteReclaimFrame.end();) {
                if (frame - mit->second > 7200) mit = failedSiteReclaimFrame.erase(mit);
                else ++mit;
            }
        }
        if (lastNukeLaunchFrame.size() > 256) {
            for (auto nit = lastNukeLaunchFrame.begin(); nit != lastNukeLaunchFrame.end();) {
                if (frame - nit->second > 7200) nit = lastNukeLaunchFrame.erase(nit);
                else ++nit;
            }
        }
        int pendingChecks = 0;
        for (auto it = pending.begin(); it != pending.end();) {
            if (((++pendingChecks) & 7) == 0 && tickTimerActive &&
                tickElapsedMs() > CPU_TICK_HARD_MS) {
                noteCpuGuard("pending cleanup deferred");
                break;
            }
            bool done = false;
            const int age = frame - it->frame;
            const UnitInfo* b = nullptr;
            if (it->builderId >= 0) {
                for (const UnitInfo& u : ownUnits) {
                    if (u.id == it->builderId) { b = &u; break; }
                }
            }
            // Record what the builder's command queue looked like on recent ticks.
            if (b) {
                it->lastCmds = b->commands;
                it->lastSeenFrame = frame;
                if (b->commands > 0 && cb->Unit_CurrentCommand_getId) {
                    int cid = cb->Unit_CurrentCommand_getId(aiId, b->id, 0);
                    it->lastCmdId = cid;
                    if (cb->Unit_CurrentCommand_getParams) {
                        float params[8] = {0, 0, 0, 0, 0, 0, 0, 0};
                        int np = cb->Unit_CurrentCommand_getParams(aiId, b->id, 0, params, 8);
                        if (np >= 3) { it->lastCmdX = params[0]; it->lastCmdZ = params[2]; }
                    }
                    if (!it->loggedActive && issuedLogs < 12 && age >= 30) {
                        it->loggedActive = true;
                        issuedLogs++;
                        char ibuf[384];
                        float cd = dist2D(b->x, b->z, it->x, it->z);
                        std::snprintf(ibuf, sizeof(ibuf),
                                      "task active def=%s(%d) at (%.0f,%.0f) kind=%d age=%d builder=%s#%d(%d) pos=(%.0f,%.0f) dist=%.0f cmds=%d cmd=%d cmdPos=(%.0f,%.0f) st=%d bb=%d",
                                      defName(it->defId).c_str(), it->defId, it->x, it->z, it->kind, age,
                                      defName(b->def).c_str(), b->id, b->def, b->x, b->z, cd,
                                      b->commands, it->lastCmdId, it->lastCmdX, it->lastCmdZ,
                                      int(b->stunned), int(b->beingBuilt));
                        log(ibuf);
                    }
                }
            }
            // Use a tight radius: tightly packed energy buildings/nano towers can
            // legitimately be closer than 40 elmos; a neighbour must not satisfy
            // another pending site. Neutral nanoframes (first 5% of build) are
            // hidden from ownUnits, so detect them to avoid duplicate orders.
            float matchR = structureMatchRadius(it->defId);
            float neutralRadius = (it->kind == 0 || it->kind == 12)
                                      ? 140.0f : std::max(matchR, 48.0f);
            bool neutralSite = neutralNanoframeNear(it->defId, it->x, it->z, neutralRadius,
                                                     it->kind == 0);
            if (neutralSite) noteActiveBuildSite(it->defId, it->x, it->z);
            if (structureExistsNear(it->defId, it->x, it->z, matchR)) {
                noteActiveBuildSite(it->defId, it->x, it->z);
                if (age > 30) {
                    float sec = float(age) / 30.0f;
                    auto bit = measuredBuildSec.find(it->defId);
                    if (bit == measuredBuildSec.end()) measuredBuildSec[it->defId] = sec;
                    else bit->second = bit->second * 0.80f + sec * 0.20f;
                }
                done = true;
            }
            // Two allied AIs can still order extractors on the same spot in
            // the same second (different factions have different mex defs).
            // Once either nanoframe/ally extractor appears, silently yield the
            // race instead of logging a giant failed-task diagnostic.
            if (!done && it->kind == 0) {
                for (const auto& ep : otherTeamExtractors) {
                    if (dist2D(ep.first, ep.second, it->x, it->z) < 120.0f) {
                        done = true;
                        sitesContestedCount++;
                        break;
                    }
                }
            }
            // Expensive buildings (gantry/fusion/nuke/LRPC/T2 labs) need many
            // minutes; never time them out on the 2-minute cheap-building timer.
            int timeoutFrames = MAX_PENDING_AGE;
            auto tdit = defs.find(it->defId);
            float targetCost = (tdit != defs.end()) ? tdit->second.costMetal : 0.0f;
            if (targetCost >= 5000.0f) timeoutFrames = 36000;       // ~20 min
            else if (targetCost >= 1500.0f) timeoutFrames = 18000;  // ~10 min
            else if (targetCost >= 300.0f) timeoutFrames = 7200;    // ~4 min
            if (!done && age > timeoutFrames) {
                if (neutralSite) {
                    // Nanoframe is still under construction; keep pending so
                    // nX + pendX keeps counting it and no duplicate is issued.
                } else if (!b || b->commands <= 0 || b->stunned || b->beingBuilt) {
                    done = true;
                } else {
                    // Builder is still busy: only abandon if it is far outside
                    // the work site (stalled walk), not while constructing.
                    float bd = dist2D(b->x, b->z, it->x, it->z);
                    float reach = footprintRadius(it->defId) + 220.0f;
                    if (bd > reach && age > timeoutFrames * 2) done = true;
                }
            }
            if (!done && it->builderId < 0 && age > 90 && !neutralSite) done = true;
            if (!done && it->builderId >= 0 && age > 20 && !neutralSite) {
                if (!b) {
                    done = true;
                } else if (b->commands <= 0 && !b->beingBuilt && !b->stunned) {
                    // Builder is idle and no structure exists at the site: the
                    // engine rejected/cancelled the placement (often synced
                    // mobile-unit or terrain check). Drop the stale task and
                    // avoid this site so expansion retries elsewhere.
                    float bd = dist2D(b->x, b->z, it->x, it->z);
                    bool possibleNow = false;
                    if (cb->Map_getElevationAt && cb->Map_isPossibleToBuildAt) {
                        float pp[3] = {it->x, cb->Map_getElevationAt(aiId, it->x, it->z), it->z};
                        possibleNow = cb->Map_isPossibleToBuildAt(aiId, it->defId, pp, 0);
                    }
                    float around[3] = {it->x,
                                       cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, it->x, it->z) : 0.0f,
                                       it->z};
                    if (frame - lastFailDiagFrame >= 300) {
                        lastFailDiagFrame = frame;
                        std::string detail;
                        detail.reserve(900);
                        char buf[640];
                        std::snprintf(buf, sizeof(buf),
                                      "build task failed def=%s(%d) at (%.0f,%.0f) kind=%d age=%d builder=%s#%d(%d) pos=(%.0f,%.0f) dist=%.0f cmds=%d lastCmds=%d lastCmd=%d lastCmdPos=(%.0f,%.0f) lastSeen=%d st=%d bb=%d possibleNow=%d",
                                      defName(it->defId).c_str(), it->defId, it->x, it->z, it->kind, age,
                                      defName(b->def).c_str(), b->id, b->def, b->x, b->z, bd,
                                      b->commands, it->lastCmds, it->lastCmdId, it->lastCmdX, it->lastCmdZ,
                                      it->lastSeenFrame, int(b->stunned), int(b->beingBuilt), int(possibleNow));
                        detail = buf;
                        int nearIds[64];
                        if (cb->getFriendlyUnitsIn) {
                            int n = cb->getFriendlyUnitsIn(aiId, around, 260.0f, false, nearIds, 64);
                            appendUnitList(detail, "nearFriend", nearIds, std::clamp(n, 0, 64), it->x, it->z);
                        }
                        if (cb->getNeutralUnitsIn) {
                            int n = cb->getNeutralUnitsIn(aiId, around, 260.0f, false, nearIds, 64);
                            appendUnitList(detail, "nearNeutral", nearIds, std::clamp(n, 0, 64), it->x, it->z);
                        }
                        if (cb->getEnemyUnitsIn) {
                            int n = cb->getEnemyUnitsIn(aiId, around, 260.0f, false, nearIds, 64);
                            appendUnitList(detail, "nearEnemy", nearIds, std::clamp(n, 0, 64), it->x, it->z);
                        }
                        if (cb->getFeaturesIn) {
                            int fids[32];
                            int nf = cb->getFeaturesIn(aiId, around, 260.0f, false, fids, 32);
                            char fbuf[48];
                            std::snprintf(fbuf, sizeof(fbuf), " features=%d", std::max(0, nf));
                            detail += fbuf;
                        }
                        log(detail);
                    }
                    if (it->kind == 1) lastEnergyFailFrame = frame;
                    // If a hidden feature was the blocker, it is visible now
                    // that our builder stood at the site: reclaim it once.
                    // Upgrades replace an existing extractor, so unrelated
                    // nearby debris is not "blocking" and must not trigger
                    // repeated reclaim orders/log spam. Also rate-limit each
                    // feature so the same wreck is not retried every tick.
                    if (frame - lastFailReclaimScanFrame >= 120 &&
                        it->kind != 12 && cb->getFeaturesIn && cb->Feature_getDef &&
                        cb->FeatureDef_isReclaimable) {
                        lastFailReclaimScanFrame = frame;
                        int fids[16];
                        int nf = cb->getFeaturesIn(aiId, around, footprintRadius(it->defId), false, fids, 16);
                        nf = std::clamp(nf, 0, 16);
                        for (int i = 0; i < nf; ++i) {
                            int fid = fids[i];
                            auto fit = failedSiteReclaimFrame.find(fid);
                            if (fit != failedSiteReclaimFrame.end() && frame - fit->second < 3600)
                                continue;
                            if (featureOrderCooling(fid)) continue;
                            int fdef = cb->Feature_getDef(aiId, fid);
                            if (fdef < 0 || !cb->FeatureDef_isReclaimable(aiId, fdef)) continue;
                            if (cb->Feature_getReclaimLeft && cb->Feature_getReclaimLeft(aiId, fid) <= 0.05f) continue;
                            if (issueReclaimFeature(it->builderId, fid)) {
                                failedSiteReclaimFrame[fid] = frame;
                                markFeatureOrder(fid);
                                char rbuf[128];
                                std::snprintf(rbuf, sizeof(rbuf), "reclaiming blocking feature %d at failed site", fid);
                                log(rbuf);
                                break;
                            }
                        }
                    }
                    int failFrames;
                    if (it->kind == 0) failFrames = possibleNow ? 3600 : 10800;
                    else if (it->kind == 12) failFrames = possibleNow ? 1200 : 7200;
                    else failFrames = possibleNow ? 2400 : 7200;
                    // A land builder that stopped far short of the site could
                    // not path there; blacklist the spot much longer so every
                    // constructor does not repeat the same cross-cliff walk.
                    if (it->kind == 0 && bd > footprintRadius(it->defId) + 500.0f)
                        failFrames = 10800;
                    bool updated = false;
                    for (FailedSite& fs : failedSites) {
                        if (fs.defId != it->defId) continue;
                        if (dist2D(fs.x, fs.z, it->x, it->z) < 100.0f) {
                            fs.untilFrame = std::max(fs.untilFrame, frame + failFrames);
                            updated = true;
                            break;
                        }
                    }
                    if (!updated)
                        failedSites.push_back({it->defId, it->x, it->z, frame + failFrames});
                    if (it->kind == 0 || it->kind == 12) {
                        for (int si = 0; si < int(metalSpotsByHome.size()); ++si) {
                            int idx = metalSpotsByHome[si];
                            if (dist2D(it->x, it->z, spotX(idx), spotZ(idx)) < 140.0f &&
                                si < int(spotHeat.size())) {
                                spotHeat[si] = std::min(4.0f, spotHeat[si] + 0.75f);
                                break;
                            }
                        }
                    }
                    done = true;
                }
            }
            if (done) it = pending.erase(it);
            else ++it;
        }
    }

    int pendingCount(int kind) const {
        int c = 0;
        for (const Pending& p : pending) if (p.kind == kind) c++;
        return c;
    }

    bool isSpotClaimed(int spotIdx, const std::vector<UnitInfo>& units) const {
        float sx = spotX(spotIdx), sz = spotZ(spotIdx);
        const float r2 = 120.0f * 120.0f;
        auto near = [&](float ux, float uz) {
            float dx = ux - sx, dz = uz - sz;
            return dx * dx + dz * dz < r2;
        };
        for (const UnitInfo& u : units) {
            if (u.isExtractor && near(u.x, u.z)) return true;
        }
        for (const auto& ap : allyExtractors) {
            if (near(ap.first, ap.second)) return true;
        }
        // Allied under-construction extractor nanoframes and neutral extractor
        // frames are reported through otherTeamExtractors, not allyExtractors.
        for (const auto& ap : otherTeamExtractors) {
            if (near(ap.first, ap.second)) return true;
        }
        for (const EnemyInfo& e : enemies) {
            if (!e.isExtractor) continue;
            if (near(e.x, e.z)) return true;
        }
        for (const Pending& p : pending) {
            if (p.kind == 0 && p.spotIndex == spotIdx) return true;
        }
        return false;
    }

    // One claim-map rebuild per decision tick. Placement scans test dozens of
    // candidate cells per tick and previously re-ran isSpotClaimed (all units
    // x all spots) for every candidate, which dominated the AI frame cost.
    void ensureSpotClaimCache() const {
        int nSpotTotal = int(metalSpots.size() / 2);
        if (spotClaimCacheFrame == frame &&
            int(spotClaimedTick.size()) == nSpotTotal)
            return;
        spotClaimCacheFrame = frame;
        spotClaimedTick.assign(size_t(std::max(0, nSpotTotal)), 0);
        for (int idx : metalSpotsByHome) {
            if (idx >= 0 && idx < nSpotTotal && isSpotClaimed(idx, ownUnits))
                spotClaimedTick[size_t(idx)] = 1;
        }
        spotClaimRebuilds++;
    }

    bool spotClaimedCached(int idx) const {
        if (idx < 0 || idx >= int(metalSpots.size() / 2)) return false;
        ensureSpotClaimCache();
        return idx < int(spotClaimedTick.size()) && spotClaimedTick[size_t(idx)] != 0;
    }

    void resetPlacementBudget() {
        placementCellsThisTick = 0;
        placementBudgetBuilder = -1;
        placementCellsThisBuilder = 0;
    }

    bool consumePlacementCell(int builderId) {
        if (placementCellsThisTick >= placementCellsPerTickLimit) return false;
        int key = builderId >= 0 ? builderId : activeBuilderId;
        if (key != placementBudgetBuilder) {
            placementBudgetBuilder = key;
            placementCellsThisBuilder = 0;
        }
        if (placementCellsThisBuilder >= placementCellsPerBuilderLimit) return false;
        if (((placementCellsThisTick + 1) & 31) == 0 && tickTimerActive &&
            tickElapsedMs() > CPU_TICK_HARD_MS) {
            noteCpuGuard("placement time cap");
            return false;
        }
        placementCellsThisTick++;
        placementCellsThisBuilder++;
        return true;
    }

    void buildLandReach() {
        landReach.clear();
        landCols = landRows = 0;
        if (!cb->Map_getElevationAt || mapW <= 0.0f || mapH <= 0.0f) return;
        landStep = std::max(64.0f, std::max(mapW, mapH) / 256.0f);
        landCols = std::max(1, int(mapW / landStep) + 1);
        landRows = std::max(1, int(mapH / landStep) + 1);
        landReach.assign(size_t(landCols) * size_t(landRows), 0);
        std::vector<float> landElev(size_t(landCols) * size_t(landRows), 0.0f);
        for (int cz = 0; cz < landRows; ++cz) {
            for (int cx = 0; cx < landCols; ++cx) {
                landElev[size_t(cz) * size_t(landCols) + size_t(cx)] =
                    cb->Map_getElevationAt(aiId, float(cx) * landStep, float(cz) * landStep);
            }
        }
        auto walkable = [&](int cx, int cz) {
            if (cx < 0 || cz < 0 || cx >= landCols || cz >= landRows) return false;
            return landElev[size_t(cz) * size_t(landCols) + size_t(cx)] >= 2.0f;
        };
        // Builders cannot climb cliff faces: reject cardinal steps steeper than
        // a conservative fraction of a bot's slope limit. The old elevation-only
        // flood treated cliff-separated valleys as walkable and sent T1 land
        // constructors on multi-minute doomed trips (seen in the 8v8 log).
        auto stepOk = [&](int ax, int az, int bx, int bz) {
            float ha = landElev[size_t(az) * size_t(landCols) + size_t(ax)];
            float hb = landElev[size_t(bz) * size_t(landCols) + size_t(bx)];
            return std::fabs(hb - ha) <= landStep * 0.34f;
        };
        int sx = std::clamp(int(home[0] / landStep), 0, landCols - 1);
        int sz = std::clamp(int(home[2] / landStep), 0, landRows - 1);
        // If the exact home cell is on a steep cliff edge, look for a nearby
        // walkable cell before giving up.
        int start = -1;
        for (int r = 0; r <= 4 && start < 0; ++r) {
            for (int dz = -r; dz <= r && start < 0; ++dz) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dz)) != r) continue;
                    int cx = sx + dx, cz = sz + dz;
                    if (walkable(cx, cz)) { start = cz * landCols + cx; break; }
                }
            }
        }
        if (start < 0) return;
        std::vector<int> q;
        q.push_back(start);
        landReach[size_t(start)] = 1;
        const int dxs[4] = {1, -1, 0, 0};
        const int dzs[4] = {0, 0, 1, -1};
        for (size_t head = 0; head < q.size(); ++head) {
            int cur = q[head];
            int cx = cur % landCols;
            int cz = cur / landCols;
            for (int k = 0; k < 4; ++k) {
                int nx = cx + dxs[k], nz = cz + dzs[k];
                if (nx < 0 || nz < 0 || nx >= landCols || nz >= landRows) continue;
                int ni = nz * landCols + nx;
                if (landReach[size_t(ni)] || !walkable(nx, nz)) continue;
                if (!stepOk(cx, cz, nx, nz)) continue;
                landReach[size_t(ni)] = 1;
                q.push_back(ni);
            }
        }
    }

    bool spotReachableByLand(float x, float z) const {
        if (landReach.empty()) return true;
        int cx = std::clamp(int(x / landStep), 0, landCols - 1);
        int cz = std::clamp(int(z / landStep), 0, landRows - 1);
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                int nx = cx + dx, nz = cz + dz;
                if (nx < 0 || nz < 0 || nx >= landCols || nz >= landRows) continue;
                if (landReach[size_t(nz) * size_t(landCols) + size_t(nx)]) return true;
            }
        }
        return false;
    }

    bool pathCrossesWater(float x1, float z1, float x2, float z2) const {
        if (!cb->Map_getElevationAt) return false;
        for (int i = 1; i <= 23; ++i) {
            float t = float(i) / 24.0f;
            float x = x1 + (x2 - x1) * t;
            float z = z1 + (z2 - z1) * t;
            if (cb->Map_getElevationAt(aiId, x, z) < 1.0f) return true;
        }
        return false;
    }

    int findUnclaimedSpot(float fromX, float fromZ, bool isCommander, int& outIdx,
                          bool landOnly = false, bool preferIsland = false,
                          bool airBuilder = false, float builderSpeed = 30.0f) {
        outIdx = -1;
        if (mexDef < 0) return -1;
        float bestScore = 1e30f;
        // Commander stays near home (avoids cliff/hill dead-ends); workers
        // can cover the full map so 80-spot maps are not capped to a small
        // home bubble, with remembered threat still priced below.
        float maxD = isCommander ? 950.0f : 11000.0f;
        float curMetalInc = (cb->Economy_getIncome && metalId >= 0)
                                ? cb->Economy_getIncome(aiId, metalId) : 0.0f;
        // Enemy pressure is loop-invariant across candidate spots; collect it
        // once instead of rescanning every enemy/memory list per spot.
        int enemyCtorCount = 0;
        for (const EnemyInfo& e : enemies) if (e.isConstructor) enemyCtorCount++;
        float parallel = 1.0f + 0.18f * float(std::min(8, enemyCtorCount));
        std::vector<const EnemyInfo*> enemyCtors;
        enemyCtors.reserve(size_t(enemyCtorCount));
        for (const EnemyInfo& e : enemies) if (e.isConstructor) enemyCtors.push_back(&e);
        std::vector<std::pair<float, float>> recentEnemyCtorMemory;
        for (const MobileMemory& m : enemyMobileMemory) {
            if (!m.isConstructor || frame - m.frame > 1500) continue;
            recentEnemyCtorMemory.push_back({m.x, m.z});
        }
        // Per-tick spot claim cache: many builders call this in one tick, so
        // rebuild claimed status once instead of scanning units per spot.
        int nSpotTotal = int(metalSpots.size() / 2);
        ensureSpotClaimCache();
        if (int(spotBuildMemo.size()) != nSpotTotal) {
            spotBuildMemo.assign(size_t(std::max(0, nSpotTotal)), -1);
            spotLandMemo.assign(size_t(std::max(0, nSpotTotal)), -1);
        }
        int spotScanChecks = 0;
        for (int idx : metalSpotsByHome) {
            if (((++spotScanChecks) & 15) == 0 && tickTimerActive &&
                tickElapsedMs() > CPU_TICK_HARD_MS) {
                noteCpuGuard("spot scan time cap");
                return -1;
            }
            if (idx >= 0 && idx < int(spotClaimedTick.size()) &&
                spotClaimedTick[size_t(idx)]) {
                spotClaimHits++;
                continue;
            }
            if (idx < 0 || idx >= nSpotTotal) continue;
            float sx = spotX(idx), sz = spotZ(idx);
            snapBuildPos(mexDef, sx, sz);
            float d = dist2D(home[0], home[2], sx, sz);
            if (d > maxD) continue;
            bool nearHuman = false;
            for (const auto& hp : humanStructures) {
                if (dist2D(hp.first, hp.second, sx, sz) < 380.0f) { nearHuman = true; break; }
            }
            if (nearHuman) continue;
            // Skip spots whose terrain footprint cannot hold an extractor and
            // spots that recently failed a build command.
            bool recentFail = false;
            for (const FailedSite& fs : failedSites) {
                if (fs.defId != mexDef) continue;
                if (frame < fs.untilFrame && dist2D(fs.x, fs.z, sx, sz) < 180.0f) {
                    recentFail = true;
                    break;
                }
            }
            if (recentFail) continue;
            // Terrain buildability and land reach are static per spot/mexDef;
            // memoize them across builders and ticks.
            if (spotBuildMemo[size_t(idx)] < 0) {
                spotBuildMemo[size_t(idx)] = canBuildAt(mexDef, sx, sz) ? 1 : 0;
            } else {
                spotMemoHits++;
            }
            if (spotBuildMemo[size_t(idx)] == 0) continue;
            bool reachableByLand = true;
            if (landOnly || preferIsland) {
                if (spotLandMemo[size_t(idx)] < 0) {
                    spotLandMemo[size_t(idx)] =
                        spotReachableByLand(sx, sz) ? 1 : 0;
                } else {
                    spotMemoHits++;
                }
                reachableByLand = spotLandMemo[size_t(idx)] != 0;
                if (landOnly && !reachableByLand) continue;
            }
            float threat = effectiveThreatAt(sx, sz);
            // Commander stays out of heavily remembered enemy concentrations;
            // constructors keep expanding (soft threat penalty, not a hard block)
            // so expansion never halts at the frontline forever.
            if (isCommander && threat > 800.0f) continue;
            if (threat > 2600.0f) continue;
            float fromD = dist2D(fromX, fromZ, sx, sz);
            // Road heat: sample the middle of the walk so a hot corridor costs
            // more than a single endpoint threat sample would suggest.
            float roadThreat = threat;
            if (fromD > 500.0f) {
                float mx = fromX + (sx - fromX) * 0.45f;
                float mz = fromZ + (sz - fromZ) * 0.45f;
                float nx = fromX + (sx - fromX) * 0.75f;
                float nz = fromZ + (sz - fromZ) * 0.75f;
                roadThreat = std::max({threat, effectiveThreatAt(mx, mz) * 0.85f,
                                       effectiveThreatAt(nx, nz) * 0.85f});
            }
            // Expansion race estimate: probability the spot is still open
            // when this constructor arrives. Visible enemy constructors and
            // the enemy base side shorten the enemy's expected claim time;
            // more observed enemy builders means parallel claim pressure.
            float ourSpeed = std::max(8.0f, builderSpeed);
            float ourTime = fromD / ourSpeed;
            float enemyClaimTime = 1e9f;
            if (mapW > 0.0f && mapH > 0.0f) {
                enemyClaimTime = dist2D(enemyBase[0], enemyBase[2], sx, sz) /
                                 (32.0f * parallel) + 12.0f;
                for (const EnemyInfo* ep : enemyCtors) {
                    float ed = dist2D(ep->x, ep->z, sx, sz);
                    if (ed < 800.0f) enemyClaimTime = std::min(enemyClaimTime, ed / 36.0f + 6.0f);
                }
                // Remembered enemy builders extend pressure at a decayed rate.
                for (const auto& mp : recentEnemyCtorMemory) {
                    float ed = dist2D(mp.first, mp.second, sx, sz);
                    if (ed < 900.0f) enemyClaimTime = std::min(enemyClaimTime,
                                                              ed / 36.0f + 10.0f);
                }
            }
            float pOpen = 0.62f;
            if (enemyClaimTime < 1e8f) {
                pOpen = 0.50f + 0.50f * (enemyClaimTime - ourTime) /
                                   std::max(45.0f, enemyClaimTime + 20.0f);
                pOpen = std::clamp(pOpen, 0.20f, 1.0f);
            }
            bool enemyCtorNear = false;
            for (const EnemyInfo* ep : enemyCtors) {
                if (dist2D(ep->x, ep->z, sx, sz) < 700.0f) {
                    enemyCtorNear = true; break;
                }
            }
            if (enemyCtorNear) pOpen *= 0.45f;
            float ourHomeD = dist2D(home[0], home[2], sx, sz);
            float theirHomeD = dist2D(enemyBase[0], enemyBase[2], sx, sz);
            if (theirHomeD < ourHomeD) pOpen *= airBuilder ? 0.88f : 0.72f;
            float baseScore = (fromD + std::min(4000.0f, roadThreat * 1.5f)) /
                              std::max(0.22f, pOpen);
            // Earlier income compounds: when income is low and the spot is
            // safe, cheaper/faster spots are worth a modest growth premium.
            if (pOpen > 0.55f && roadThreat < 250.0f)
                baseScore *= 1.0f - std::clamp(0.10f - curMetalInc / 900.0f, 0.0f, 0.10f);
            if (airBuilder && ourHomeD > 2500.0f) baseScore *= 0.86f;
            float score = baseScore;
            if (preferIsland && !reachableByLand)
                score = (fromD * 0.60f + std::min(4000.0f, threat * 1.5f)) /
                        std::max(0.22f, pOpen);
            for (const LostStructure& ls : lostStructures) {
                if ((ls.defId != mexDef && ls.defId != advMexDef) ||
                    frame - ls.frame > 3600) continue;
                if (dist2D(ls.x, ls.z, sx, sz) > 140.0f) continue;
                float rec = 1.0f - std::clamp(float(frame - ls.frame) / 3600.0f, 0.0f, 1.0f);
                score -= 450.0f * rec;
            }
            if (mapSharePressure > 1.01f) score /= std::min(1.25f, mapSharePressure);
            // Recent extractor loss / failed build heat raises the price of
            // the same spot until it cools down.
            int heatIdx = (idx >= 0 && idx < int(spotHomeIndex.size()))
                              ? spotHomeIndex[size_t(idx)] : -1;
            if (heatIdx >= 0 && heatIdx < int(spotHeat.size()))
                score += std::min(1200.0f, spotHeat[size_t(heatIdx)] * 240.0f) *
                         (pOpen > 0.5f ? 1.0f : 0.6f);
            if (score < bestScore) {
                bestScore = score;
                outIdx = idx;
            }
        }
        if (outIdx >= 0 && frame - lastExpansionPickLogFrame >= 240) {
            lastExpansionPickLogFrame = frame;
            int si = -1;
            for (int k = 0; k < int(metalSpotsByHome.size()); ++k)
                if (metalSpotsByHome[k] == outIdx) { si = k; break; }
            float heat = (si >= 0 && si < int(spotHeat.size())) ? spotHeat[si] : 0.0f;
            float sx = spotX(outIdx), sz = spotZ(outIdx);
            char exb[230];
            std::snprintf(exb, sizeof(exb),
                          "expansion: pick spot=%d at (%.0f,%.0f) score=%.0f threat=%.0f heat=%.2f from=(%.0f,%.0f) air=%d landOnly=%d",
                          outIdx, sx, sz, bestScore, effectiveThreatAt(sx, sz), heat,
                          fromX, fromZ, int(airBuilder), int(landOnly));
            log(exb);
        }
        return outIdx;
    }

    float footprintRadius(int defId) const {
        auto it = defs.find(defId);
        if (it == defs.end()) return 70.0f;
        float hx = float(it->second.xsize) * 8.0f * 0.5f;
        float hz = float(it->second.zsize) * 8.0f * 0.5f;
        return std::sqrt(hx * hx + hz * hz) + 32.0f;
    }

    float footprintHalfDiagonal(int defId) const {
        auto it = defs.find(defId);
        if (it == defs.end()) return 24.0f;
        float hx = float(it->second.xsize) * 8.0f * 0.5f;
        float hz = float(it->second.zsize) * 8.0f * 0.5f;
        return std::sqrt(hx * hx + hz * hz);
    }

    float terrainRelief(float x, float z, float radius) const {
        if (!cb->Map_getElevationAt) return 0.0f;
        float h0 = cb->Map_getElevationAt(aiId, x, z);
        float maxDiff = 0.0f;
        for (int ring = 0; ring < 3; ++ring) {
            float r = radius * (ring == 0 ? 0.45f : (ring == 1 ? 0.75f : 1.0f));
            for (int k = 0; k < 12; ++k) {
                float a = 2.0f * PI * float(k) / 12.0f + 0.17f;
                float h = cb->Map_getElevationAt(aiId, x + std::cos(a) * r, z + std::sin(a) * r);
                maxDiff = std::max(maxDiff, std::fabs(h - h0));
            }
        }
        return maxDiff;
    }

    bool isUnitOpenGround(float x, float z, float radius = 90.0f,
                          float maxRelief = 50.0f) const {
        if (!cb->Map_getElevationAt) return true;
        if (openGroundCache.size() > 8192) openGroundCache.clear();
        openGroundCacheFrame = frame;
        TerrainCacheKey key;
        key.x = int(std::lround(x * 64.0f));
        key.z = int(std::lround(z * 64.0f));
        key.radius = int(std::lround(radius * 64.0f));
        key.relief = int(std::lround(maxRelief * 64.0f));
        auto cit = openGroundCache.find(key);
        if (cit != openGroundCache.end()) return cit->second != 0;
        bool open = true;
        if (x < 160.0f || z < 160.0f || x > mapW - 160.0f || z > mapH - 160.0f) {
            open = false;
        } else {
            float h0 = cb->Map_getElevationAt(aiId, x, z);
            if (h0 < 2.0f) {
                open = false;
            } else {
                for (int ring = 0; ring < 2 && open; ++ring) {
                    float r = radius * (ring == 0 ? 0.55f : 1.0f);
                    for (int k = 0; k < 8; ++k) {
                        float a = 2.0f * PI * float(k) / 8.0f + 0.31f;
                        float h = cb->Map_getElevationAt(aiId, x + std::cos(a) * r,
                                                         z + std::sin(a) * r);
                        if (h < 2.0f || std::fabs(h - h0) > maxRelief) {
                            open = false;
                            break;
                        }
                    }
                }
            }
        }
        if (openGroundCache.size() < 8192)
            openGroundCache[key] = open ? 1 : 0;
        return open;
    }

    // Large factories need a clear, reasonably flat apron around their exit
    // so produced units do not pile against a cliff, hill or shoreline.
    bool factoryApronClear(int defId, float x, float z) const {
        if (!cb->Map_getElevationAt) return true;
        float apron = manufacturingKeepout(defId) + 70.0f;
        if (!isUnitOpenGround(x, z, apron, 65.0f)) return false;
        return true;
    }

    bool canBuildAt(int defId, float x, float z) const {
        if (!cb->Map_getElevationAt) return false;
        float h = cb->Map_getElevationAt(aiId, x, z);
        bool waterDef = isWaterOnlyDef(defId);
        if (waterDef) {
            if (h > 1.0f) return false;
            float needDepth = 2.0f;
            auto dit = defs.find(defId);
            if (dit != defs.end()) needDepth = std::max(needDepth, dit->second.minWaterDepth + 0.5f);
            if (h > -needDepth) return false;
        } else {
            if (h < 2.0f) return false;
        }
        float pos[3] = {x, h, z};
        if (cb->Map_isPossibleToBuildAt &&
            !cb->Map_isPossibleToBuildAt(aiId, defId, pos, 0))
            return false;
        if (!waterDef) {
            // Reject steep hillside/cliff footprints before issuing build orders
            // (the engine repeatedly rejects them, leaving builders stuck).
            float hx = 28.0f, hz = 28.0f;
            auto dit = defs.find(defId);
            if (dit != defs.end()) {
                hx = std::max(12.0f, float(dit->second.xsize) * 4.0f * 0.8f);
                hz = std::max(12.0f, float(dit->second.zsize) * 4.0f * 0.8f);
            }
            float minH = h, maxH = h;
            const float dxs[8] = {hx, -hx, 0, 0, hx * 0.7f, hx * 0.7f, -hx * 0.7f, -hx * 0.7f};
            const float dzs[8] = {0, 0, hz, -hz, hz * 0.7f, -hz * 0.7f, hz * 0.7f, -hz * 0.7f};
            for (int i = 0; i < 8; ++i) {
                float eh = cb->Map_getElevationAt(aiId, x + dxs[i], z + dzs[i]);
                if (eh < 2.0f) return false;
                minH = std::min(minH, eh);
                maxH = std::max(maxH, eh);
            }
            if (maxH - minH > 26.0f) return false;
        }
        return true;
    }

    bool hasEnoughWaterArea(float cx, float cz, int defId) const {
        if (!cb->Map_getElevationAt) return false;
        float needDepth = 4.0f;
        auto dit = defs.find(defId);
        if (dit != defs.end()) needDepth = std::max(needDepth, dit->second.minWaterDepth + 1.0f);
        auto waterAt = [&](float x, float z) {
            if (x < 220.0f || z < 220.0f || x > mapW - 220.0f || z > mapH - 220.0f) return false;
            float h = cb->Map_getElevationAt(aiId, x, z);
            return h <= -needDepth;
        };
        if (!waterAt(cx, cz)) return false;
        // Reject tiny ponds/puddles: require a full open-water disc large
        // enough to build a shipyard and move ships out, not just one wet tile.
        const int angles = 12;
        for (float r : {180.0f, 300.0f}) {
            for (int k = 0; k < angles; ++k) {
                float a = 2.0f * PI * float(k) / float(angles);
                if (!waterAt(cx + std::cos(a) * r, cz + std::sin(a) * r)) return false;
            }
        }
        int ok = 0, total = 0;
        for (int k = 0; k < angles; ++k) {
            float a = 2.0f * PI * float(k) / float(angles);
            total++;
            if (waterAt(cx + std::cos(a) * 430.0f, cz + std::sin(a) * 430.0f)) ok++;
        }
        return ok * 4 >= total * 3; // at least 75% of the outer ring is deep water
    }

    void detectWaterNear() {
        waterScanned = true;
        waterScanAttempts++;
        if (navalFactoryDef < 0 || !cb->Map_getElevationAt) return;
        float bestD = 1e30f, bx = 0.0f, bz = 0.0f;
        bool found = false;
        auto tryPoint = [&](float x, float z) {
            if (x < 260.0f || z < 260.0f || x > mapW - 260.0f || z > mapH - 260.0f) return;
            if (!canBuildAt(navalFactoryDef, x, z)) return;
            if (!hasEnoughWaterArea(x, z, navalFactoryDef)) return;
            float d = dist2D(x, z, home[0], home[2]);
            if (d < bestD) { bestD = d; bx = x; bz = z; found = true; }
        };
        for (int ring = 1; ring <= 14 && !found; ++ring) {
            float r = float(ring) * 320.0f;
            int slots = std::max(8, int(2.0f * PI * r / 320.0f));
            for (int k = 0; k < slots; ++k) {
                float ang = 2.0f * PI * float(k) / float(slots);
                tryPoint(home[0] + std::cos(ang) * r, home[2] + std::sin(ang) * r);
            }
        }
        if (!found) {
            int cols = std::clamp(int(mapW / 420.0f), 2, 24);
            int rows = std::clamp(int(mapH / 420.0f), 2, 24);
            for (int r = 0; r < rows && !found; ++r) {
                for (int c = 0; c < cols; ++c) {
                    tryPoint((float(c) + 0.5f) * mapW / float(cols),
                             (float(r) + 0.5f) * mapH / float(rows));
                    if (found) break;
                }
            }
        }
        if (found) {
            hasWaterNear = true;
            waterPoint[0] = bx;
            waterPoint[1] = bz;
            char buf[160];
            float depth = -(cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, bx, bz) : 0.0f);
            std::snprintf(buf, sizeof(buf), "water detected at (%.0f,%.0f) distance=%.0f depth=%.0f navalFactory=%s(%d)",
                          bx, bz, bestD, depth, defName(navalFactoryDef).c_str(), navalFactoryDef);
            log(buf);
        }
    }

    bool nearbyUnitOccupies(float x, float z, float radius) const {
        float pos[3] = {x, cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, x, z) : 0.0f, z};
        int ids[64];
        if (cb->getFriendlyUnitsIn) {
            int n = cb->getFriendlyUnitsIn(aiId, pos, radius, false, ids, 64);
            n = std::clamp(n, 0, 64);
            for (int i = 0; i < n; ++i) {
                float upos[3] = {0, 0, 0};
                if (cb->Unit_getPos) cb->Unit_getPos(aiId, ids[i], upos);
                if (dist2D(upos[0], upos[2], x, z) < radius) return true;
            }
        }
        if (cb->getNeutralUnitsIn) {
            int n = cb->getNeutralUnitsIn(aiId, pos, radius, false, ids, 64);
            n = std::clamp(n, 0, 64);
            for (int i = 0; i < n; ++i) {
                float upos[3] = {0, 0, 0};
                if (cb->Unit_getPos) cb->Unit_getPos(aiId, ids[i], upos);
                if (dist2D(upos[0], upos[2], x, z) < radius) return true;
            }
        }
        return false;
    }

    float protectedValueNear(float x, float z, float radius) const {
        float value = 0.0f;
        ownUnitGrid.query(x, z, radius, gridScratch);
        for (int idx : gridScratch) {
            if (idx < 0 || idx >= int(ownUnits.size())) continue;
            const UnitInfo& u = ownUnits[idx];
            if (u.beingBuilt || u.isMobileBuilder) continue;
            if (dist2D(u.x, u.z, x, z) > radius) continue;
            auto dit = defs.find(u.def);
            if (dit == defs.end()) continue;
            float w = 0.35f;
            if (u.isFactory) w = 2.0f;
            else if (u.isExtractor) w = 1.5f;
            else if (u.isEnergy || (converterDef >= 0 && u.def == converterDef) ||
                     (advEnergyDef >= 0 && u.def == advEnergyDef) ||
                     (fusionDef >= 0 && u.def == fusionDef) ||
                     (advancedFusionDef >= 0 && u.def == advancedFusionDef)) w = 1.2f;
            value += dit->second.costMetal * w;
        }
        return value + threatAt(x, z) * 0.5f;
    }

    bool buildCellFree(int defId, float x, float z, float useClear, float footprint,
                       float candidateRadius, bool waterDef, bool largeDef, bool mfgDef,
                       float failedSkip) {
        float newHx = 16.0f, newHz = 16.0f;
        if (auto ndit = defs.find(defId); ndit != defs.end()) {
            newHx = float(ndit->second.xsize) * 4.0f;
            newHz = float(ndit->second.zsize) * 4.0f;
        }
        auto boxesOverlap = [&](float ux, float uz, int udef) {
            auto uit = defs.find(udef);
            if (uit == defs.end()) return false;
            float uhx = float(uit->second.xsize) * 4.0f;
            float uhz = float(uit->second.zsize) * 4.0f;
            return std::fabs(ux - x) < newHx + uhx &&
                   std::fabs(uz - z) < newHz + uhz;
        };
        // Single spatial query covers both footprint overlap and the wider
        // manufacturing keep-out radius.
        float gridR = std::max(620.0f, useClear + 120.0f);
        ownUnitGrid.query(x, z, gridR, gridScratch);
        for (int idx : gridScratch) {
            if (idx < 0 || idx >= int(ownUnits.size())) continue;
            const UnitInfo& u = ownUnits[idx];
            if (boxesOverlap(u.x, u.z, u.def)) return false;
            if (std::fabs(u.x - x) <= useClear && std::fabs(u.z - z) <= useClear &&
                dist2D(u.x, u.z, x, z) < useClear)
                return false;
            if (!mfgDef && isManufacturingDef(u.def)) {
                float need = manufacturingKeepout(u.def) + candidateRadius;
                if (std::fabs(u.x - x) <= need && std::fabs(u.z - z) <= need &&
                    dist2D(u.x, u.z, x, z) < need)
                    return false;
            }
        }
        for (const Pending& p : pending) {
            if (boxesOverlap(p.x, p.z, p.defId)) return false;
            float need = useClear;
            if (largeDef && isLargeBuildingDef(p.defId))
                need = std::max(need, footprint + footprintHalfDiagonal(p.defId) + 140.0f);
            if (std::fabs(p.x - x) > need || std::fabs(p.z - z) > need) {
                // still check manufacturing keepout below
            } else if (dist2D(p.x, p.z, x, z) < need) return false;
            if (!mfgDef && isManufacturingDef(p.defId)) {
                float mneed = manufacturingKeepout(p.defId) + candidateRadius;
                if (std::fabs(p.x - x) <= mneed && std::fabs(p.z - z) <= mneed &&
                    dist2D(p.x, p.z, x, z) < mneed)
                    return false;
            }
        }
        // Large/important buildings also keep clear of other large footprints
        // in the same grid scan above.
        if (largeDef) {
            for (int idx : gridScratch) {
                if (idx < 0 || idx >= int(ownUnits.size())) continue;
                const UnitInfo& u = ownUnits[idx];
                if (!isLargeBuildingDef(u.def)) continue;
                float need = std::max(useClear,
                                      footprint + footprintHalfDiagonal(u.def) + 140.0f);
                if (std::fabs(u.x - x) <= need && std::fabs(u.z - z) <= need &&
                    dist2D(u.x, u.z, x, z) < need)
                    return false;
            }
        }
        for (const auto& hp : humanStructures) {
            float need = 520.0f + candidateRadius;
            if (std::fabs(hp.first - x) > need || std::fabs(hp.second - z) > need) continue;
            if (dist2D(hp.first, hp.second, x, z) < need) return false;
        }
        for (int idx : metalSpotsByHome) {
            float sx = spotX(idx), sz = spotZ(idx);
            float spotNeed = mfgDef
                                 ? manufacturingKeepout(defId) + candidateRadius
                                 : 130.0f;
            if (std::fabs(sx - x) > spotNeed || std::fabs(sz - z) > spotNeed) continue;
            if (spotClaimedCached(idx)) continue;
            if (dist2D(sx, sz, x, z) < spotNeed) return false;
        }
        for (const FailedSite& fs : failedSites) {
            if (fs.defId != defId) continue;
            if (frame < fs.untilFrame && dist2D(fs.x, fs.z, x, z) < failedSkip)
                return false;
        }
        if (inReservedStreet(x, z, candidateRadius)) return false;
        if (!canBuildAt(defId, x, z)) return false;
        if (mfgDef && !waterDef && !factoryApronClear(defId, x, z)) return false;
        // Engine occupancy query is the most expensive check, so only run it
        // after every cheap terrain/layout test has passed.
        if (nearbyUnitOccupies(x, z, useClear)) return false;
        return true;
    }

    // Footprint-aligned block placement: grow orthogonal to a same-def kin
    // instead of filling arbitrary rings. This keeps generator/converter yards
    // and defense clusters compact with no wasted gaps between same-size cells.
    float latticeAisleWidth() const {
        return std::clamp(streetHalfWidth * 2.0f, 64.0f, 320.0f);
    }

    bool findLatticeSpotAround(int defId, float anchorX, float anchorZ, float clearance,
                               float& outX, float& outZ, float maxDist = 600.0f,
                               float pitchOverride = 0.0f) {
        if (!cb->Map_getElevationAt) return false;
        auto dit = defs.find(defId);
        if (dit == defs.end()) return false;
        const DefInfo& dd = dit->second;
        float pitch = pitchOverride;
        if (pitch <= 0.0f)
            pitch = Placement::latticePitch(dd.xsize, dd.zsize, clearance);
        pitch = std::max(16.0f, pitch);
        PlacementFailKey failKey;
        failKey.defId = defId;
        failKey.cx = quantPlacement(anchorX, 1.0f / 16.0f);
        failKey.cz = quantPlacement(anchorZ, 1.0f / 16.0f);
        failKey.clearance = quantPlacement(clearance, 1.0f / 8.0f);
        failKey.startR = 0;
        failKey.maxR = quantPlacement(maxDist, 1.0f / 8.0f);
        failKey.step = quantPlacement(pitch, 1.0f / 4.0f);
        failKey.arc = 0;
        if (placementFailedRecently(failKey)) return false;
        float hx = float(dd.xsize) * 4.0f;
        float hz = float(dd.zsize) * 4.0f;
        float footprint = std::sqrt(hx * hx + hz * hz);
        float candidateRadius = footprintHalfDiagonal(defId);
        bool waterDef = isWaterOnlyDef(defId);
        bool largeDef = isLargeBuildingDef(defId);
        bool mfgDef = isManufacturingDef(defId);
        float failedSkip = std::max(clearance + 25.0f, 110.0f);

        // Base the grid on an existing/planned kin nearest the anchor so new
        // blocks continue the same lattice instead of drifting.
        float baseX = anchorX, baseZ = anchorZ;
        float bestD = maxDist * 2.0f;
        int sameDefNear = 0;
        for (const UnitInfo& u : ownUnits) {
            if (u.def != defId) continue;
            float d = dist2D(u.x, u.z, anchorX, anchorZ);
            if (d <= maxDist) sameDefNear++;
            if (!u.beingBuilt && d < bestD) { bestD = d; baseX = u.x; baseZ = u.z; }
        }
        for (const Pending& q : pending) {
            if (q.defId != defId) continue;
            float d = dist2D(q.x, q.z, anchorX, anchorZ);
            if (d <= maxDist) sameDefNear++;
            if (d < bestD) { bestD = d; baseX = q.x; baseZ = q.z; }
        }
        bool newCluster = false;
        float clusterOffset = 0.0f;
        if (sameDefNear >= 16) {
            // Cap a same-def block at ~16 and seed a fresh block one aisle away.
            float aisle = latticeAisleWidth();
            float clusterSpan = 4.0f * pitch;
            clusterOffset = clusterSpan + aisle;
            // Seed new blocks away from the enemy-facing base axis first.
            float dx = -baseAxisX, dz = -baseAxisZ;
            if (std::fabs(dx) + std::fabs(dz) < 0.01f) { dx = 1.0f; dz = 0.0f; }
            if ((sameDefNear / 16) % 2 == 1) {
                float px = -dz, pz = dx;
                dx = px; dz = pz;
            }
            baseX = anchorX + dx * clusterOffset;
            baseZ = anchorZ + dz * clusterOffset;
            newCluster = true;
        }
        (void)newCluster;
        snapBuildPos(defId, baseX, baseZ);
        int maxRing = std::max(2, int(std::ceil((maxDist + clusterOffset) / pitch)));
        for (int ring = 1; ring <= maxRing; ++ring) {
            for (int dz = -ring; dz <= ring; ++dz) {
                for (int dx = -ring; dx <= ring; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dz)) != ring) continue;
                    float x = baseX + float(dx) * pitch;
                    float z = baseZ + float(dz) * pitch;
                    if (dist2D(x, z, anchorX, anchorZ) > maxDist + clusterOffset + 0.5f) continue;
                    if (x < 220.0f || z < 220.0f || x > mapW - 220.0f || z > mapH - 220.0f) continue;
                    if (!consumePlacementCell(-1)) return false;
                    {
                        float h = cb->Map_getElevationAt(aiId, x, z);
                        if (waterDef ? (h > 1.0f) : (h < 2.0f)) continue;
                    }
                    snapBuildPos(defId, x, z);
                    if (x < 220.0f || z < 220.0f || x > mapW - 220.0f || z > mapH - 220.0f) continue;
                    if (!buildCellFree(defId, x, z, clearance, footprint, candidateRadius,
                                       waterDef, largeDef, mfgDef, failedSkip))
                        continue;
                    // Tiling census: nearest same-def building distance.
                    float nearestKin = -1.0f;
                    for (const UnitInfo& u : ownUnits) {
                        if (u.def != defId || u.beingBuilt) continue;
                        float d = dist2D(u.x, u.z, x, z);
                        if (nearestKin < 0.0f || d < nearestKin) nearestKin = d;
                    }
                    if (nearestKin >= 0.0f) {
                        if (nearestKin <= pitch * 1.42f + 16.0f) ++latticeFlushCount;
                        else if (nearestKin >= latticeAisleWidth()) ++latticeIsleCount;
                        else ++latticeApartCount;
                    }
                    placementFailCache.erase(failKey);
                    outX = x; outZ = z;
                    return true;
                }
            }
        }
        notePlacementFailure(failKey);
        return false;
    }

    bool findBuildSpotAround(float cx, float cz, int defId, float clearance, float& outX, float& outZ,
                             float startR = 0.0f, float maxR = 2400.0f,
                             float radiusStep = 110.0f, float arcStep = 180.0f) {
        if (!cb->Map_getElevationAt) return false;
        PlacementFailKey failKey;
        failKey.defId = defId;
        failKey.cx = quantPlacement(cx, 1.0f / 16.0f);
        failKey.cz = quantPlacement(cz, 1.0f / 16.0f);
        failKey.clearance = quantPlacement(clearance, 1.0f / 8.0f);
        failKey.startR = quantPlacement(startR, 1.0f / 8.0f);
        failKey.maxR = quantPlacement(maxR, 1.0f / 8.0f);
        failKey.step = quantPlacement(radiusStep, 1.0f / 4.0f);
        failKey.arc = quantPlacement(arcStep, 1.0f / 4.0f);
        if (placementFailedRecently(failKey)) return false;
        float gap = (radiusStep < 60.0f) ? 0.0f : 20.0f;
        float r0 = std::max(startR, clearance + gap);
        // First pass keeps generous spacing. If friendly units crowd the base
        // (mobile units can be moved by bugger-off), retry with just enough
        // clearance to avoid overlapping footprints instead of failing forever.
        float footprint = 0.0f;
        if (auto dit = defs.find(defId); dit != defs.end()) {
            float hx = float(dit->second.xsize) * 8.0f * 0.5f;
            float hz = float(dit->second.zsize) * 8.0f * 0.5f;
            footprint = std::sqrt(hx * hx + hz * hz);
        }
        float minClear = std::max(50.0f, footprint + 18.0f);
        // Large factories/strategic buildings must keep enough free space around
        // their exit paths even when the base gets crowded; never relax their
        // clearance all the way down to footprint+18.
        if (isManufacturingDef(defId))
            minClear = std::max(minClear, manufacturingKeepout(defId));
        else if (isLargeBuildingDef(defId))
            minClear = std::max(minClear, clearance * 0.65f);
        bool waterDef = isWaterOnlyDef(defId);
        bool largeDef = isLargeBuildingDef(defId);
        bool mfgDef = isManufacturingDef(defId);
        float candidateRadius = footprintHalfDiagonal(defId);
        for (int pass = 0; pass < 3; ++pass) {
            float useClear = (pass == 0) ? clearance
                                         : (pass == 1 ? std::min(clearance, minClear)
                                                      : std::max(24.0f, std::min(clearance, minClear) * 0.75f));
            // Manufacturing exits must keep their apron even on the dense pass.
            if (mfgDef)
                useClear = std::max(useClear, manufacturingKeepout(defId));
            float radStep = (pass == 2) ? std::max(24.0f, radiusStep * 0.45f) : radiusStep;
            float arcStepUse = (pass == 2) ? std::max(36.0f, arcStep * 0.45f) : arcStep;
            float passMaxR = (pass == 2) ? std::min(maxR, 1100.0f) : maxR;
            int steps = std::max(1, int((passMaxR - r0) / radStep) + 1);
            for (int si = 0; si < steps; ++si) {
                float r = r0 + float(si) * radStep;
                int slots = std::max(8, std::min(72, int((2.0f * PI * r) / std::max(16.0f, arcStepUse))));
                for (int k = 0; k < slots; ++k) {
                    float ang = (2.0f * PI * float(k)) / float(slots) + 0.37f;
                    float x = cx + std::cos(ang) * r;
                    float z = cz + std::sin(ang) * r;
                    if (x < 220.0f || z < 220.0f || x > mapW - 220.0f || z > mapH - 220.0f) continue;
                    if (!consumePlacementCell(-1)) return false;
                    {
                        float h = cb->Map_getElevationAt(aiId, x, z);
                        if (waterDef ? (h > 1.0f) : (h < 2.0f)) continue;
                    }

                    // Validate the exact snapped position the engine will use.
                    snapBuildPos(defId, x, z);
                    if (x < 220.0f || z < 220.0f || x > mapW - 220.0f || z > mapH - 220.0f) continue;
                    {
                        float h = cb->Map_getElevationAt(aiId, x, z);
                        if (waterDef ? (h > 1.0f) : (h < 2.0f)) continue;
                    }

                    float failedSkip = std::max(clearance + 25.0f, 110.0f);
                    if (!buildCellFree(defId, x, z, useClear, footprint, candidateRadius,
                                       waterDef, largeDef, mfgDef, failedSkip))
                        continue;

                    placementFailCache.erase(failKey);
                    outX = x;
                    outZ = z;
                    return true;
                }
            }
        }
        notePlacementFailure(failKey);
        return false;
    }

    bool findBuildSpot(int defId, float clearance, float& outX, float& outZ,
                       float startR = 0.0f, float maxR = 2400.0f) {
        return findBuildSpotAround(home[0], home[2], defId, clearance, outX, outZ, startR, maxR);
    }

    // Compact base layout anchors: later factories/turrets/AA pack around the
    // first factory, while generators/converters/AA pack around the nearest
    // economy building instead of scattering across the whole base radius.
    bool factoryClusterAnchor(float& ax, float& az) const {
        const UnitInfo* best = nullptr;
        float bestD = 1e30f;
        for (const UnitInfo& u : ownUnits) {
            if (!isManufacturingDef(u.def) || u.def == navalFactoryDef) continue;
            if (u.beingBuilt) continue;
            float d = dist2D(u.x, u.z, home[0], home[2]);
            if (d < bestD) { bestD = d; best = &u; }
        }
        if (best) { ax = best->x; az = best->z; return true; }
        bool foundPending = false;
        float px = 0.0f, pz = 0.0f;
        bestD = 1e30f;
        for (const Pending& q : pending) {
            if (!isManufacturingDef(q.defId) || q.defId == navalFactoryDef) continue;
            float d = dist2D(q.x, q.z, home[0], home[2]);
            if (d < bestD) { bestD = d; px = q.x; pz = q.z; foundPending = true; }
        }
        if (foundPending) { ax = px; az = pz; return true; }
        ax = home[0]; az = home[2];
        return false;
    }

    bool economyClusterAnchor(float& ax, float& az) const {
        auto isEcoDef = [&](int defId) {
            return (converterDef >= 0 && defId == converterDef) ||
                   (advConverterDef >= 0 && defId == advConverterDef) ||
                   (advEnergyDef >= 0 && defId == advEnergyDef) ||
                   (fusionDef >= 0 && defId == fusionDef) ||
                   (advancedFusionDef >= 0 && defId == advancedFusionDef) ||
                   (energyDef >= 0 && defId == energyDef) ||
                   (solarDef >= 0 && defId == solarDef) ||
                   (windDef >= 0 && defId == windDef);
        };
        float sumX = 0.0f, sumZ = 0.0f;
        int count = 0;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            if (!(u.isEnergy || isEcoDef(u.def))) continue;
            sumX += u.x; sumZ += u.z; ++count;
        }
        for (const Pending& q : pending) {
            bool eco = (q.kind == 1 || q.kind == 9 || q.kind == 13 || q.kind == 14);
            if (!eco) continue;
            sumX += q.x; sumZ += q.z; ++count;
        }
        if (count > 0) {
            ax = sumX / float(count);
            az = sumZ / float(count);
            return true;
        }
        ax = home[0]; az = home[2];
        return false;
    }

    bool radarSiteCovered(float x, float z, float overlap = 0.45f) const {
        auto check = [&](int defId, float ux, float uz) {
            if (defId != radarDef && defId != advRadarDef) return false;
            auto dit = defs.find(defId);
            if (dit == defs.end() || dit->second.radarRadius <= 1.0f) return false;
            return dist2D(ux, uz, x, z) < dit->second.radarRadius * overlap;
        };
        for (const UnitInfo& u : ownUnits) {
            if (check(u.def, u.x, u.z)) return true;
        }
        for (const Pending& q : pending) {
            if (q.kind == 4 && check(q.defId, q.x, q.z)) return true;
        }
        return false;
    }

    bool isCommanderUnit(int unitId) const {
        for (int id : commanderUnitIds) if (id == unitId) return true;
        return false;
    }

    bool issueStop(int unitId) {
        if (!cb->Engine_handleCommand || unitId < 0) return false;
        SStopUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        bool ok = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_STOP, &cmd) == 0;
        if (ok) statsStopOrders++;
        return ok;
    }

    bool issueMove(int unitId, float x, float y, float z) {
        if (!cb->Engine_handleCommand || unitId < 0) return false;
        SMoveUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        float pos[3] = {x, y, z};
        cmd.toPos_posF3 = pos;
        bool ok = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_MOVE, &cmd) == 0;
        if (ok) statsMoveOrders++;
        return ok;
    }

    bool issueBuild(int unitId, int defId, float x, float z, bool factoryOrder,
                    bool ignoreBudget = false) {
        if (!cb->Engine_handleCommand || unitId < 0 || defId < 0) return false;
        // Keep a low-energy guard for very expensive energy consumers only.
        // Metal construction is no longer rationed by an in-flight ledger:
        // builders spend continuously and factory queues keep moving.
        if (!factoryOrder && !ignoreBudget && openingComplete &&
            cb->Economy_getCurrent && cb->Economy_getStorage &&
            cb->Economy_getIncome && cb->Economy_getUsage) {
            auto dit = defs.find(defId);
            if (dit != defs.end() && dit->second.costEnergy > 200.0f && energyId >= 0) {
                const std::string& ln = dit->second.lowerName;
                bool makesPower = dit->second.energyMake > 0.05f ||
                                  dit->second.windGen > 0.05f ||
                                  contains(ln, "fus") || contains(ln, "sol") ||
                                  contains(ln, "win") || contains(ln, "geo") ||
                                  contains(ln, "makr");
                float eCur = cb->Economy_getCurrent(aiId, energyId);
                float eStore = cb->Economy_getStorage(aiId, energyId);
                float eInc = cb->Economy_getIncome(aiId, energyId);
                float eUse = cb->Economy_getUsage(aiId, energyId);
                float eFloor = std::max(40.0f, eStore * 0.02f);
                if (!makesPower && eCur < eFloor && eInc < eUse - 1.0f) return false;
            }
        }
        // Never send the commander to distant/hill sites; constructors handle
        // far expansion. Keep the commander working on low ground near home.
        if (!factoryOrder && isCommanderUnit(unitId)) {
            if (dist2D(x, z, home[0], home[2]) > 750.0f) return false;
            if (cb->Map_getElevationAt) {
                float hy = cb->Map_getElevationAt(aiId, home[0], home[2]);
                float ty = cb->Map_getElevationAt(aiId, x, z);
                if (ty > hy + 70.0f) return false;
            }
        }
        SBuildUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        cmd.toBuildUnitDefId = defId;
        // Factory build orders carry no target position/facing parameters.
        cmd.facing = factoryOrder ? UNIT_COMMAND_BUILD_NO_FACING : 0;
        float pos[3] = {x, 0.0f, z};
        if (factoryOrder) {
            cmd.buildPos_posF3 = nullptr;
        } else {
            pos[1] = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, x, z) : 0.0f;
            cmd.buildPos_posF3 = pos;
        }
        int ret = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1, COMMAND_UNIT_BUILD, &cmd);
        if (ret == 0) {
            statsBuildOrders++;
            if (factoryOrder) statsFactoryOrders++;
            else statsStructureOrders++;
        }
        return ret == 0;
    }

    bool issueFight(int unitId, float x, float y, float z) {
        if (!cb->Engine_handleCommand) return false;
        SFightUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        float pos[3] = {x, y, z};
        cmd.toPos_posF3 = pos;
        int ret = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1, COMMAND_UNIT_FIGHT, &cmd);
        if (ret == 0) statsFightOrders++;
        return ret == 0;
    }

    bool issueAttackUnit(int unitId, int targetId) {
        if (!cb->Engine_handleCommand || unitId < 0 || targetId < 0) return false;
        SAttackUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        cmd.toAttackUnitId = targetId;
        int ret = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_ATTACK, &cmd);
        if (ret == 0) statsFightOrders++;
        return ret == 0;
    }

    bool issueGuard(int unitId, int targetId) {
        if (!cb->Engine_handleCommand || targetId < 0) return false;
        SGuardUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        cmd.toGuardUnitId = targetId;
        bool ok = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_GUARD, &cmd) == 0;
        if (ok) statsGuardOrders++;
        return ok;
    }

    bool issueReclaimUnit(int unitId, int targetUnitId) {
        if (!cb->Engine_handleCommand || unitId < 0 || targetUnitId < 0) return false;
        SReclaimUnitUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        cmd.toReclaimUnitId = targetUnitId;
        int ret = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_RECLAIM_UNIT, &cmd);
        if (ret == 0) statsReclaimOrders++;
        return ret == 0;
    }

    bool issueReclaimFeature(int unitId, int featureId) {
        if (!cb->Engine_handleCommand || featureId < 0) return false;
        SReclaimFeatureUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        cmd.toReclaimFeatureId = featureId;
        bool ok = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_RECLAIM_FEATURE, &cmd) == 0;
        if (ok) statsReclaimOrders++;
        return ok;
    }

    bool issueRepair(int unitId, int targetId) {
        if (!cb->Engine_handleCommand || targetId < 0) return false;
        SRepairUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        cmd.toRepairUnitId = targetId;
        bool ok = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_REPAIR, &cmd) == 0;
        if (ok) statsRepairOrders++;
        return ok;
    }

    bool issueResurrectArea(int unitId, float x, float z, float radius) {
        if (!cb->Engine_handleCommand || unitId < 0) return false;
        SResurrectAreaUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        float pos[3] = {x, cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, x, z) : 0.0f, z};
        cmd.pos_posF3 = pos;
        cmd.radius = radius;
        return cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                        COMMAND_UNIT_RESURRECT_AREA, &cmd) == 0;
    }

    bool guardTargetsUnit(int unitId, int targetId) const {
        if (!cb->Unit_getCurrentCommands || !cb->Unit_CurrentCommand_getId ||
            !cb->Unit_CurrentCommand_getParams) return false;
        int n = cb->Unit_getCurrentCommands(aiId, unitId);
        for (int i = 0; i < n && i < 8; ++i) {
            if (cb->Unit_CurrentCommand_getId(aiId, unitId, i) != KORG_CMD_GUARD) continue;
            float params[4] = {0, 0, 0, 0};
            int np = cb->Unit_CurrentCommand_getParams(aiId, unitId, i, params, 4);
            if (np >= 1 && int(params[0]) == targetId) return true;
        }
        return false;
    }

    bool tryRepair(const UnitInfo& builder, bool energyLow, std::vector<int>& usedRepairs) {
        const UnitInfo* best = nullptr;
        float bestD = 1e30f;
        for (const UnitInfo& u : ownUnits) {
            if (u.id == builder.id || u.beingBuilt) continue;
            if (u.maxHealth <= 0.0f || u.health >= u.maxHealth * 0.97f) continue;
            if (std::find(usedRepairs.begin(), usedRepairs.end(), u.id) != usedRepairs.end()) continue;
            if (dist2D(u.x, u.z, home[0], home[2]) > 2600.0f) continue;
            float d = dist2D(builder.x, builder.z, u.x, u.z);
            float hpFrac = std::clamp(u.health / u.maxHealth, 0.0f, 1.0f);
            // More heavily damaged and more critical assets get repair
            // priority over pristine-ish filler buildings.
            d -= (1.0f - hpFrac) * 650.0f;
            if (u.isEnergy && energyLow) d -= 350.0f;
            if (u.isCombat) d -= 250.0f;
            if (u.isFactory) d -= 250.0f;
            if (u.def == shieldDef) d -= 450.0f;
            if (u.def == antinukeDef || u.def == nukeDef || u.def == lrpcDef)
                d -= 500.0f;
            if (u.def == fusionDef || u.def == advancedFusionDef)
                d -= 350.0f;
            if (u.def == gantDef || u.def == airFactoryDef ||
                u.def == advAirFactoryDef || u.def == navalFactoryDef)
                d -= 200.0f;
            if (hpFrac < 0.25f) d -= 200.0f;
            if (d < bestD) { bestD = d; best = &u; }
        }
        if (!best) return false;
        if (!issueRepair(builder.id, best->id)) return false;
        usedRepairs.push_back(best->id);
        if (frame - lastRepairPriorityLogFrame >= 300) {
            lastRepairPriorityLogFrame = frame;
            char rpbuf[190];
            std::snprintf(rpbuf, sizeof(rpbuf),
                          "repair priority: %s#%d -> %s#%d hp=%.0f%% score=%.0f",
                          defName(builder.def).c_str(), builder.id,
                          defName(best->def).c_str(), best->id,
                          100.0f * best->health / std::max(1.0f, best->maxHealth),
                          bestD);
            log(rpbuf);
        }
        return true;
    }

    bool tryReclaimObsolete(const UnitInfo& builder) {
        int basicConv = 0, advConv = 0, advEnergy = 0, fusion = 0, advFusion = 0;
        int basicEnergy = 0, advFactory = 0;
        auto isBasicEnergy = [&](int defId) {
            return defId == energyDef || defId == solarDef || defId == windDef;
        };
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            if (u.def == converterDef) basicConv++;
            else if (advConverterDef >= 0 && u.def == advConverterDef) advConv++;
            else if (advEnergyDef >= 0 && u.def == advEnergyDef) advEnergy++;
            else if (fusionDef >= 0 && u.def == fusionDef) fusion++;
            else if (advancedFusionDef >= 0 && u.def == advancedFusionDef) advFusion++;
            else if (isBasicEnergy(u.def)) basicEnergy++;
            if (advFactoryDef >= 0 && u.def == advFactoryDef) advFactory++;
        }
        float eIncNow = (cb->Economy_getIncome && energyId >= 0)
                            ? cb->Economy_getIncome(aiId, energyId) : 0.0f;
        float eUseNow = (cb->Economy_getUsage && energyId >= 0)
                            ? cb->Economy_getUsage(aiId, energyId) : 0.0f;
        float mCurNow = (cb->Economy_getCurrent && metalId >= 0)
                            ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
        bool powerHeadroom = eIncNow > eUseNow * 1.15f + 10.0f;
        bool groundNearHome = false;
        for (const EnemyInfo& e : enemies) {
            if (e.isAir) continue;
            if (dist2D(e.x, e.z, home[0], home[2]) < 2200.0f) {
                groundNearHome = true; break;
            }
        }
        bool t2BankPhase = false;
        if (!groundNearHome && advFactoryDef >= 0 && advMexDef >= 0) {
            if (advFactory >= 1) t2BankPhase = true;
            for (const Pending& q : pending) {
                if (q.defId == advFactoryDef || q.kind == 5) {
                    t2BankPhase = true; break;
                }
            }
        }
        bool latePower = fusion >= 5;
        int basicEnergyKeep = 1000000;
        if (advFusion >= 1 && (powerHeadroom || advFusion >= 2)) {
            basicEnergyKeep = 2;
        } else if (latePower && (fusion >= 1 || advEnergy >= 2) && powerHeadroom) {
            basicEnergyKeep = 8;
        } else if (latePower && basicEnergy > 40 && (fusion >= 1 || advEnergy >= 2)) {
            basicEnergyKeep = 24;
        } else if (t2BankPhase && powerHeadroom && mCurNow < 2200.0f) {
            // T1 structures are the metal bank for the T2 lab and first T2
            // constructor: reclaim spare solar/wind beyond a safe baseline.
            basicEnergyKeep = preferWind ? 6 : 3;
        }
        const UnitInfo* best = nullptr;
        float bestD = 1e30f;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || u.id == builder.id || u.isMobileBuilder) continue;
            bool obsolete = false;
            if (u.def == converterDef && advConv >= 1 &&
                ((latePower && basicConv > 2) ||
                 (t2BankPhase && basicConv > 1)))
                obsolete = true;
            if (u.def == factoryDef && t2BankPhase) obsolete = true;
            if (isBasicEnergy(u.def) && basicEnergy > basicEnergyKeep) obsolete = true;
            if (u.def == fusionDef && advFusion >= 1 && fusion > 1 && powerHeadroom)
                obsolete = true;
            if (!obsolete) continue;
            auto rit = obsoleteReclaimAt.find(u.id);
            if (rit != obsoleteReclaimAt.end() && frame - rit->second < 1200) continue;
            float d = dist2D(builder.x, builder.z, u.x, u.z);
            if (d > 2600.0f) continue;
            if (d < bestD) { bestD = d; best = &u; }
        }
        if (!best) return false;
        if (!issueReclaimUnit(builder.id, best->id)) return false;
        if (best->def == factoryDef) t1LabRetired = true;
        if (frame - lastObsoleteReclaimLogFrame >= 300) {
            lastObsoleteReclaimLogFrame = frame;
            char orbuf[200];
            std::snprintf(orbuf, sizeof(orbuf),
                          "obsolete reclaim: %s#%d -> %s#%d fusion=%d bank=%d",
                          defName(builder.def).c_str(), builder.id,
                          defName(best->def).c_str(), best->id, fusion,
                          int(t2BankPhase));
            log(orbuf);
        }
        obsoleteReclaimAt[best->id] = frame;
        selfReclaimedBuildings[best->id] = frame;
        if (obsoleteReclaimAt.size() > 256) {
            for (auto it = obsoleteReclaimAt.begin(); it != obsoleteReclaimAt.end();) {
                if (frame - it->second > 3600) it = obsoleteReclaimAt.erase(it);
                else ++it;
            }
        }
        return true;
    }

    void gatherFeaturesCached(float cx, float cz, float radius, std::vector<int>& out) {
        if (!cb->getFeaturesIn) return;
        for (FeatureScanCacheEntry& e : featureScanCache) {
            if (frame - e.frame <= FEATURE_SCAN_TTL && frame >= e.frame &&
                std::fabs(e.x - cx) <= 24.0f && std::fabs(e.z - cz) <= 24.0f &&
                std::fabs(e.radius - radius) <= 1.0f) {
                for (int fid : e.ids) {
                    if (std::find(out.begin(), out.end(), fid) == out.end())
                        out.push_back(fid);
                }
                return;
            }
        }
        float center[3] = {cx,
                           cb->Map_getElevationAt
                               ? cb->Map_getElevationAt(aiId, cx, cz) : home[1],
                           cz};
        int featureIds[128];
        int n = cb->getFeaturesIn(aiId, center, radius, false, featureIds, 128);
        n = std::clamp(n, 0, 128);
        if (featureScanCache.size() >= 24) {
            featureScanCache.erase(
                std::remove_if(featureScanCache.begin(), featureScanCache.end(),
                               [&](const FeatureScanCacheEntry& e) {
                                   return frame - e.frame > FEATURE_SCAN_TTL * 2;
                               }),
                featureScanCache.end());
            if (featureScanCache.size() >= 24) featureScanCache.erase(featureScanCache.begin());
        }
        FeatureScanCacheEntry entry;
        entry.x = cx; entry.z = cz; entry.radius = radius; entry.frame = frame;
        entry.ids.assign(featureIds, featureIds + n);
        for (int fid : entry.ids) {
            if (std::find(out.begin(), out.end(), fid) == out.end())
                out.push_back(fid);
        }
        featureScanCache.push_back(std::move(entry));
    }

    const FeatureMetaCacheEntry& featureMeta(int featureId) {
        auto it = featureMetaCache.find(featureId);
        if (it != featureMetaCache.end() &&
            frame - it->second.frame <= FEATURE_META_TTL &&
            frame >= it->second.frame)
            return it->second;
        if (it == featureMetaCache.end() && featureMetaCache.size() > 2048) {
            for (auto mit = featureMetaCache.begin(); mit != featureMetaCache.end();) {
                if (frame - mit->second.frame > 600) mit = featureMetaCache.erase(mit);
                else ++mit;
            }
            if (featureMetaCache.size() > 2048) featureMetaCache.clear();
        }
        FeatureMetaCacheEntry m;
        m.frame = frame;
        if (cb->Feature_getDef) m.defId = cb->Feature_getDef(aiId, featureId);
        if (m.defId >= 0 && cb->FeatureDef_isReclaimable)
            m.reclaimable = cb->FeatureDef_isReclaimable(aiId, m.defId);
        else if (m.defId >= 0)
            m.reclaimable = true;
        if (m.defId >= 0 && cb->FeatureDef_getContainedResource && metalId >= 0) {
            m.metal = cb->FeatureDef_getContainedResource(aiId, m.defId, metalId);
            m.energy = energyId >= 0
                           ? cb->FeatureDef_getContainedResource(aiId, m.defId, energyId)
                           : 0.0f;
        }
        if (cb->Feature_getReclaimLeft)
            m.reclaimLeft = cb->Feature_getReclaimLeft(aiId, featureId);
        if (cb->Feature_getPosition) {
            float pos[3] = {0.0f, 0.0f, 0.0f};
            cb->Feature_getPosition(aiId, featureId, pos);
            m.x = pos[0]; m.z = pos[2];
        }
        if (cb->Feature_getResurrectDef)
            m.resurrectDef = cb->Feature_getResurrectDef(aiId, featureId);
        auto res = featureMetaCache.insert_or_assign(featureId, m);
        return res.first->second;
    }

    bool tryReclaim(const UnitInfo& builder, bool energyLow, std::vector<int>& usedFeatures) {
        if (!cb->getFeaturesIn || !cb->Feature_getDef || !cb->Feature_getPosition) return false;
        std::vector<int> featureList;
        auto gatherFeatures = [&](float cx, float cz, float radius) {
            gatherFeaturesCached(cx, cz, radius, featureList);
        };
        gatherFeatures(home[0], home[2], 1600.0f);
        bool farField = dist2D(builder.x, builder.z, home[0], home[2]) > 1200.0f;
        if (farField) gatherFeatures(builder.x, builder.z, 900.0f);
        // Resurrection support bots also scavenge the wreck field around the
        // fighting army when there is nothing left to raise; the field they
        // clean is worth more than the builder's next marginal base job.
        bool frontWreckSearch = false;
        if (resurrectDef >= 0 && builder.def == resurrectDef) {
            float fx = 0.0f, fz = 0.0f;
            int fc = 0;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                fx += u.x; fz += u.z; fc++;
            }
            if (fc > 0) {
                fx /= float(fc); fz /= float(fc);
                if (dist2D(fx, fz, home[0], home[2]) > 900.0f) {
                    gatherFeatures(fx, fz, 1100.0f);
                    frontWreckSearch = true;
                }
            }
        }
        int n = int(featureList.size());
        // Resource-need weighting: energy reclaim matters most when power is
        // short; metal reclaim matters when metal stalls or storage is low.
        float mCur = cb->Economy_getCurrent ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
        float mInc = cb->Economy_getIncome ? cb->Economy_getIncome(aiId, metalId) : 0.0f;
        float mUse = cb->Economy_getUsage ? cb->Economy_getUsage(aiId, metalId) : 0.0f;
        float mSto = cb->Economy_getStorage ? cb->Economy_getStorage(aiId, metalId) : 0.0f;
        float eCur = cb->Economy_getCurrent ? cb->Economy_getCurrent(aiId, energyId) : 0.0f;
        float eSto = cb->Economy_getStorage ? cb->Economy_getStorage(aiId, energyId) : 0.0f;
        bool metalLow = (mUse > 0.0f && mInc < mUse + 1.0f) || (mSto > 0.0f && mCur < mSto * 0.25f);
        bool powerLow = energyLow || (eSto > 0.0f && eCur < eSto * 0.25f);
        int bestId = -1;
        float bestD = 1e30f;
        float bestX = 0.0f, bestZ = 0.0f;
        for (int i = 0; i < n; ++i) {
            int fid = featureList[size_t(i)];
            if (std::find(usedFeatures.begin(), usedFeatures.end(), fid) != usedFeatures.end()) continue;
            if (featureOrderCooling(fid)) continue;
            const FeatureMetaCacheEntry& fm = featureMeta(fid);
            if (fm.defId < 0) continue;
            // Use the FeatureDef-level callback (present in all supported
            // Recoil releases) instead of the newer per-feature
            // Feature_isReclaimable that older engine ABIs do not have.
            if (cb->Feature_getReclaimLeft && fm.reclaimLeft <= 0.05f) continue;
            if (cb->FeatureDef_isReclaimable && !fm.reclaimable) continue;
            float m = fm.metal, e = fm.energy;
            if (cb->FeatureDef_getContainedResource && metalId >= 0 &&
                m <= 0.01f && e <= 0.01f)
                continue;
            // Value-aware score: closer features preferred, with bonuses for
            // the resource we currently need most.
            float score = dist2D(builder.x, builder.z, fm.x, fm.z);
            if (powerLow && e > 0.01f) score -= 700.0f + std::min(300.0f, e * 4.0f);
            else if (e > 0.01f) score -= 100.0f + std::min(120.0f, e * 1.5f);
            if (metalLow && m > 0.01f) score -= 450.0f + std::min(250.0f, m * 8.0f);
            else if (m > 0.01f) score -= 120.0f + std::min(100.0f, m * 3.0f);
            if (score < bestD) {
                bestD = score; bestId = fid;
                bestX = fm.x; bestZ = fm.z;
            }
        }
        if (bestId < 0) return false;
        if (!issueReclaimFeature(builder.id, bestId)) return false;
        usedFeatures.push_back(bestId);
        markFeatureOrder(bestId);
        bool farTarget = dist2D(bestX, bestZ, home[0], home[2]) > 1200.0f;
        if ((farField || frontWreckSearch) && farTarget &&
            frame - lastFieldReclaimLogFrame >= 300) {
            lastFieldReclaimLogFrame = frame;
            char frbuf[190];
            std::snprintf(frbuf, sizeof(frbuf),
                          "field reclaim: %s#%d -> feature#%d at (%.0f,%.0f)",
                          defName(builder.def).c_str(), builder.id,
                          bestId, bestX, bestZ);
            log(frbuf);
        }
        return true;
    }

    bool tryResurrect(const UnitInfo& builder, std::vector<int>& usedFeatures) {
        if (resurrectDef < 0 || builder.def != resurrectDef) return false;
        if (!cb->getFeaturesIn || !cb->Feature_getPosition || !cb->Feature_getResurrectDef) return false;
        float centers[2][3] = {{home[0], home[1], home[2]}, {home[0], home[1], home[2]}};
        int nCenters = 1;
        // Wreck field follows the army: if the main force is away, look around
        // its centroid as well as home.
        float ax = 0, az = 0; int ac = 0;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt) continue;
            ax += u.x; az += u.z; ac++;
        }
        if (ac > 0) {
            ax /= float(ac); az /= float(ac);
            if (dist2D(ax, az, home[0], home[2]) > 600.0f) {
                centers[1][0] = ax; centers[1][2] = az;
                centers[1][1] = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, ax, az) : home[1];
                nCenters = 2;
            }
        }
        int bestId = -1;
        float bestD = 1e30f, bx = 0.0f, bz = 0.0f;
        int bestResDef = -1;
        std::vector<int> featureList;
        for (int ci = 0; ci < nCenters; ++ci)
            gatherFeaturesCached(centers[ci][0], centers[ci][2], 2400.0f, featureList);
        for (int fid : featureList) {
            if (std::find(usedFeatures.begin(), usedFeatures.end(), fid) != usedFeatures.end()) continue;
            if (featureOrderCooling(fid)) continue;
            const FeatureMetaCacheEntry& fm = featureMeta(fid);
            if (fm.resurrectDef < 0) continue;
            float d = dist2D(builder.x, builder.z, fm.x, fm.z);
            if (auto rdit = defs.find(fm.resurrectDef); rdit != defs.end()) {
                float val = std::max(20.0f, rdit->second.costMetal) * 1.5f;
                d -= std::min(700.0f, val);
                if (rdit->second.role == UnitRole::Heavy ||
                    rdit->second.role == UnitRole::Artillery)
                    d -= 120.0f;
            }
            if (d < bestD) {
                bestD = d; bestId = fid; bx = fm.x; bz = fm.z;
                bestResDef = fm.resurrectDef;
            }
        }
        if (bestId < 0) return false;
        if (!issueResurrectArea(builder.id, bx, bz, 80.0f)) return false;
        usedFeatures.push_back(bestId);
        markFeatureOrder(bestId);
        if (frame - lastResurrectLogFrame >= 300) {
            lastResurrectLogFrame = frame;
            char rzbuf[190];
            std::snprintf(rzbuf, sizeof(rzbuf),
                          "resurrect priority: %s#%d -> %s#%d score=%.0f at (%.0f,%.0f)",
                          defName(builder.def).c_str(), builder.id,
                          defName(bestResDef).c_str(), bestResDef, bestD, bx, bz);
            log(rzbuf);
        }
        return true;
    }

    bool underAttack() const {
        for (const EnemyInfo& e : enemies) {
            if (dist2D(e.x, e.z, home[0], home[2]) < 1800.0f) return true;
        }
        return false;
    }

    void defenseAnchor(float& tx, float& tz) const {
        if (!threatDirection(tx, tz)) {
            tx = enemyBase[0];
            tz = enemyBase[2];
        }
    }

    void ensureWorkerRoles() {
        // More workers on resource buildings (extractors/power/converters)
        // and fewer permanently parked on support tasks; every role still
        // falls back to support/defence/tech when its primary work is done.
        static const WorkerRole pattern[16] = {
            WorkerRole::Extractor, WorkerRole::Power, WorkerRole::Converter, WorkerRole::Extractor,
            WorkerRole::Power, WorkerRole::Converter, WorkerRole::Support, WorkerRole::Extractor,
            WorkerRole::Power, WorkerRole::Converter, WorkerRole::Extractor, WorkerRole::Support,
            WorkerRole::Power, WorkerRole::Converter, WorkerRole::Extractor, WorkerRole::Extractor
        };
        std::vector<const UnitInfo*> fresh;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            bool isCom = isCommanderDef(u.def);
            if (!isCom && !isRealConstructorDef(u.def)) continue;
            if (workerRoles.find(u.id) != workerRoles.end()) continue;
            fresh.push_back(&u);
        }
        std::sort(fresh.begin(), fresh.end(), [](const UnitInfo* a, const UnitInfo* b) {
            return a->id < b->id;
        });
        for (const UnitInfo* up : fresh) {
            const UnitInfo& u = *up;
            bool isCom = isCommanderDef(u.def);
            if (isCom) {
                workerRoles[u.id] = WorkerRole::Support;
                continue;
            }
            // Water/air-capable constructors are the only ones that can claim
            // island/water-separated spots, so keep them on extractor duty.
            bool waterMover = false;
            auto dit = defs.find(u.def);
            if (dit != defs.end()) {
                const DefInfo& d = dit->second;
                waterMover = d.isAir || d.maxWaterDepth >= 100.0f || isWaterOnlyDef(u.def);
            }
            if (hoverCtorDef >= 0 && u.def == hoverCtorDef) waterMover = true;
            if (waterMover) {
                workerRoles[u.id] = WorkerRole::Extractor;
                continue;
            }
            // Advanced (T2) land constructors are the only ones able to build
            // Moho extractors, fusion, LRPC/anti-nuke/nuke and gantries; keep
            // them mostly on Support/Extractor duty instead of economy tasks.
            bool advancedCtor = false;
            if (dit != defs.end()) {
                const DefInfo& d = dit->second;
                auto has = [&](int id) {
                    if (id < 0) return false;
                    return std::find(d.buildOptions.begin(), d.buildOptions.end(), id) !=
                           d.buildOptions.end();
                };
                advancedCtor = has(advMexDef) || has(lrpcDef) || has(nukeDef) ||
                               has(gantDef) || has(fusionDef);
            }
            if (advancedCtor) {
                static const WorkerRole advPattern[6] = {
                    WorkerRole::Support, WorkerRole::Extractor, WorkerRole::Support,
                    WorkerRole::Extractor, WorkerRole::Support, WorkerRole::Converter
                };
                workerRoles[u.id] = advPattern[(advWorkerRoleCounter++) % 6];
            } else {
                workerRoles[u.id] = pattern[(workerRoleCounter++) % 16];
            }
        }
    }

    // Constructor survival only: pull mobile builders away from nearby enemy
    // ground units toward a safer factory/home or directly out of reach. The
    // commander is deliberately excluded (its recall/stuck safety stays off).
    void runBuilderSafety() {
        if (ownUnits.empty() || enemies.empty()) return;
        if (builderFleeUntil.size() > 256) {
            for (auto it = builderFleeUntil.begin(); it != builderFleeUntil.end();) {
                if (frame >= it->second + 300) it = builderFleeUntil.erase(it);
                else ++it;
            }
        }
        std::vector<const UnitInfo*> ownedFactories;
        for (const UnitInfo& v : ownUnits) {
            if (v.beingBuilt || v.isMobileBuilder) continue;
            if (isManufacturingDef(v.def)) ownedFactories.push_back(&v);
        }
        std::vector<int> nearEnemies;
        for (UnitInfo& u : ownUnits) {
            if (!isConstructionUnit(u) || u.stunned) continue;
            auto fit = builderFleeUntil.find(u.id);
            if (fit != builderFleeUntil.end() && frame < fit->second) continue;
            const EnemyInfo* close = nullptr;
            float best = 1e30f;
            enemyGrid.query(u.x, u.z, 650.0f, nearEnemies);
            for (int ei : nearEnemies) {
                if (ei < 0 || ei >= int(enemies.size())) continue;
                const EnemyInfo& e = enemies[size_t(ei)];
                if (e.isAir || e.isEconomy || e.isConstructor || e.isExtractor)
                    continue;
                auto ed = defs.find(e.def);
                if (ed != defs.end() && !ed->second.canAttack &&
                    ed->second.weaponRange <= 1.0f)
                    continue;
                float d = dist2D(u.x, u.z, e.x, e.z);
                float dangerReach = 320.0f;
                if (ed != defs.end()) {
                    dangerReach = std::max(280.0f, ed->second.weaponRange * 0.9f + 90.0f);
                    dangerReach = std::min(dangerReach, 650.0f);
                }
                if (d < dangerReach && d < best) { best = d; close = &e; }
            }
            if (!close) continue;
            float tx = home[0], tz = home[2];
            bool found = false;
            const UnitInfo* safeFac = nullptr;
            float bestFacD = 1e30f;
            for (const UnitInfo* vp : ownedFactories) {
                const UnitInfo& v = *vp;
                if (dist2D(v.x, v.z, close->x, close->z) < 700.0f) continue;
                float d = dist2D(u.x, u.z, v.x, v.z);
                if (d < bestFacD) { bestFacD = d; safeFac = &v; }
            }
            // Prefer a short local dodge away from the threat for outer
            // builders; only fall back all the way to a factory/home when one
            // is already close. Long cross-map retreats abandoned outer
            // extractor sites and wasted the whole builder trip.
            if (safeFac && bestFacD <= 1100.0f) {
                tx = safeFac->x; tz = safeFac->z; found = true;
            } else if (dist2D(u.x, u.z, home[0], home[2]) <= 1300.0f &&
                       dist2D(home[0], home[2], close->x, close->z) > 650.0f) {
                tx = home[0]; tz = home[2]; found = true;
            }
            if (!found ||
                dist2D(tx, tz, close->x, close->z) <= best + 50.0f) {
                float dx = u.x - close->x, dz = u.z - close->z;
                float len = std::sqrt(dx * dx + dz * dz);
                if (len < 1.0f) { dx = -baseAxisX; dz = -baseAxisZ; len = 1.0f; }
                dx /= len; dz /= len;
                // Blend the dodge with a pull toward home so a fast raider
                // does not herd outer builders farther away from support.
                float hx = home[0] - u.x, hz = home[2] - u.z;
                float hl = std::sqrt(hx * hx + hz * hz);
                if (hl > 1.0f) {
                    dx = dx * 0.72f + (hx / hl) * 0.28f;
                    dz = dz * 0.72f + (hz / hl) * 0.28f;
                    len = std::max(0.01f, std::sqrt(dx * dx + dz * dz));
                    dx /= len; dz /= len;
                }
                float bSpeed = 0.0f, eSpeed = 0.0f;
                if (auto bit = defs.find(u.def); bit != defs.end()) bSpeed = bit->second.speed;
                if (auto eit = defs.find(close->def); eit != defs.end()) eSpeed = eit->second.speed;
                float dodge = (bSpeed > 1.0f && eSpeed > bSpeed * 1.05f)
                                  ? 620.0f : 480.0f;
                tx = clampMapX(u.x + dx * dodge, 220.0f);
                tz = clampMapZ(u.z + dz * dodge, 220.0f);
            }
            float ty = cb->Map_getElevationAt
                           ? cb->Map_getElevationAt(aiId, tx, tz) : u.y;
            if (!issueMove(u.id, tx, ty, tz)) continue;
            // Release this builder from its in-flight site record so it can
            // resume work after fleeing. If a nanoframe has actually started
            // (common for T2 labs and other large projects), keep the pending
            // record detached so another builder can adopt and finish the same
            // site instead of ordering duplicate projects elsewhere.
            for (auto pit = pending.begin(); pit != pending.end();) {
                if (pit->builderId != u.id) { ++pit; continue; }
                float neutralR = (pit->kind == 0 || pit->kind == 12)
                                     ? 140.0f
                                     : std::max(structureMatchRadius(pit->defId), 48.0f);
                bool started = neutralNanoframeNear(pit->defId, pit->x, pit->z,
                                                    neutralR, pit->kind == 0);
                if (started) {
                    noteActiveBuildSite(pit->defId, pit->x, pit->z);
                    pit->builderId = -1;
                    ++pit;
                } else {
                    // Keep the site pending for another constructor to adopt;
                    // do not delete construction work just because one builder
                    // had to dodge a local threat.
                    pit->builderId = -1;
                    pit->frame = frame;
                    ++pit;
                }
            }
            builderFleeUntil[u.id] = frame + 120;
            // Keep the same-tick idle dispatch from immediately replacing the
            // retreat move with a new build job.
            u.commands = std::max(1, u.commands);
            if (frame - lastBuilderRetreatLogFrame >= 300) {
                lastBuilderRetreatLogFrame = frame;
                char brbuf[200];
                std::snprintf(brbuf, sizeof(brbuf),
                              "builder retreat: %s#%d from %s#%d at (%.0f,%.0f) -> (%.0f,%.0f)",
                              defName(u.def).c_str(), u.id,
                              defName(close->def).c_str(), close->id,
                              u.x, u.z, tx, tz);
                log(brbuf);
            }
        }
    }

    void assignBuilderTasks(int nMex, int nEnergy, int nAdvEnergy, int nFusion,
                            int nFactory, int nAdvFactory,
                            int nGant, int nAirFactory, int nAdvAirFactory,
                            int nDefense, int nAA, int nRadar, int nNano,
                            int nConverter, int nJammer,
                            int nAntinuke, int nNuke, int nLRPC, int nNavalFactory,
                            int pendMex, int pendEnergy, int pendFactory, int pendAdvFactory,
                            int pendGant, int pendDef, int pendAA, int pendRadar, int pendNano,
                            int pendAdvEnergy, int pendAirFactory, int pendAdvAirFactory,
                            int pendFusion, int pendConverter, int pendJammer,
                            int pendAntinuke, int pendNuke, int pendLRPC, int pendNavalFactory) {
        // Wait only briefly for spawn setup; BAR commanders are also flagged
        // stunned in collectUnits() and are skipped until they can act.
        if (frame < 30) return;
        resetPlacementBudget();

        updateStreetGeometry();
        if (!streetLogged) {
            streetLogged = true;
            char sbuf[160];
            std::snprintf(sbuf, sizeof(sbuf),
                          "base streets half=%.0f reach=%.0f pitch=720 phase=360",
                          streetHalfWidth, streetReach);
            log(sbuf);
        }
        int nAdvFusionNow = 0;
        if (advancedFusionDef >= 0) {
            for (const UnitInfo& u : ownUnits)
                if (u.def == advancedFusionDef) nAdvFusionNow++;
        }
        int nAdvMex = 0;
        if (advMexDef >= 0) {
            for (const UnitInfo& u : ownUnits)
                if (u.def == advMexDef) nAdvMex++;
        }
        int pendAdvFusion = pendingCount(22);

        // Idle mobile builders sorted with constructors before the commander.
        std::vector<int> idle;
        for (size_t i = 0; i < ownUnits.size(); ++i) {
            const UnitInfo& u = ownUnits[i];
            if (!u.isMobileBuilder || u.beingBuilt || u.stunned || u.commands > 0) continue;
            // BAR's commander assist drones are support units handled by
            // runNanoAssist(); they must not be dispatched like constructors.
            if (isAssistDroneDef(u.def) || isBaseBuilderDef(u.def)) continue;
            bool isCom = isCommanderDef(u.def);
            if (u.def != resurrectDef && !isCom && !isRealConstructorDef(u.def)) continue;
            bool hasPending = false;
            for (const Pending& p : pending) {
                if (p.builderId == u.id) { hasPending = true; break; }
            }
            if (hasPending) continue;
            idle.push_back(int(i));
        }
        std::sort(idle.begin(), idle.end(), [&](int a, int b) {
            const UnitInfo& ua = ownUnits[a];
            const UnitInfo& ub = ownUnits[b];
            // prefer a non-commander for dangerous/far work
            bool ca = isCommanderDef(ua.def);
            bool cb_ = isCommanderDef(ub.def);
            if (ca != cb_) return !ca;
            return defs[ua.def].costMetal > defs[ub.def].costMetal;
        });

        float mIncomeRaw = cb->Economy_getIncome ? cb->Economy_getIncome(aiId, metalId) : 0.0f;
        float mIncome = mIncomeRaw * difficultyIncomeMult();
        float eCur = cb->Economy_getCurrent ? cb->Economy_getCurrent(aiId, energyId) : 0.0f;
        float eIncome = cb->Economy_getIncome ? cb->Economy_getIncome(aiId, energyId) : 0.0f;
        float eUsage = cb->Economy_getUsage ? cb->Economy_getUsage(aiId, energyId) : 0.0f;
        float eStorage = cb->Economy_getStorage ? cb->Economy_getStorage(aiId, energyId) : 0.0f;
        bool inDanger = underAttack();
        bool groundThreatNearBase = false;
        for (const EnemyInfo& e : enemies) {
            if (e.isAir) continue;
            if (dist2D(e.x, e.z, home[0], home[2]) < 2200.0f) {
                groundThreatNearBase = true;
                break;
            }
        }
        bool energyLow = (eIncome < eUsage + 0.5f) || (eStorage > 0.0f && eCur < eStorage * 0.25f);
        bool powerDeficit = energyLow && (eIncome < eUsage * 1.12f + 4.0f);
        float freeEnergyNow = std::max(0.0f, eIncome - eUsage);
        if (!energyEmaInit) {
            energyEmaInit = true;
            freeEnergyEma = freeEnergyNow;
            energyDemandEma = std::max(0.0f, eUsage);
        } else {
            freeEnergyEma = freeEnergyEma * 0.90f + freeEnergyNow * 0.10f;
            energyDemandEma = energyDemandEma * 0.90f + std::max(0.0f, eUsage) * 0.10f;
        }
        int enemyAir = countEnemyAir();
        int enemyAirNear = countEnemyAirNear(home[0], home[2], 3200.0f);
        int enemyAirMem = rememberedEnemyAirCount();
        bool enemyAirKnown = enemyAir > 0 || enemyAirNear > 0 || enemyAirMem > 0;
        int enemyNukes = 0;
        for (const EnemyInfo& e : enemies) if (e.isNuke) enemyNukes++;
        float effIncome = std::max(0.0f, mIncome);
        // Live energy price (converter ratio floor + deficit premium) and the
        // displaced-stream charge for non-upgrade projects.
        float baseEnergyPrice = 0.0143f;
        if (converterDef >= 0) {
            auto cdit = defs.find(converterDef);
            if (cdit != defs.end() && cdit->second.converterRatio > 0.0001f)
                baseEnergyPrice = cdit->second.converterRatio;
        }
        float energyDeficit = std::max(0.0f, eUsage + 0.5f - eIncome);
        float energyPrice = baseEnergyPrice *
            (1.0f + std::min(1.25f, energyDeficit / std::max(1.0f, eIncome)));
        lastEnergyPrice = energyPrice;
        int upgradeBacklog = std::max(0, nMex - nAdvMex);
        int pendingMex2S = pendingCount(12);
        float displacedBase = float(upgradeBacklog) * 0.006f +
                              float(pendingMex2S) * 0.01f +
                              float(pendingCount(0)) * 0.004f;
        float displacedRate = std::min(0.35f, displacedBase);
        lastDisplacedRate = displacedRate;

        float mCurNow = (cb->Economy_getCurrent && metalId >= 0)
                            ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
        float mStoreNow = (cb->Economy_getStorage && metalId >= 0)
                              ? cb->Economy_getStorage(aiId, metalId) : 0.0f;
        float metalFill = (mStoreNow > 100.0f)
                              ? std::clamp(mCurNow / mStoreNow, 0.0f, 1.0f) : -1.0f;
        float energyFill = (eStorage > 100.0f)
                               ? std::clamp(eCur / eStorage, 0.0f, 1.0f) : -1.0f;
        {
            int own = nMex + pendMex;
            int enemyVisible = 0;
            for (const EnemyInfo& e : enemies) if (e.isExtractor) enemyVisible++;
            int enemyRemembered = 0;
            for (const EnemyStructureMemory& m : enemyStructureMemory) {
                if (frame - m.frame > 2400) continue;
                auto md = defs.find(m.defId);
                if (md != defs.end() && md->second.extractsMetal > 0.01f) enemyRemembered++;
            }
            int enemyEst = std::max(enemyVisible, enemyRemembered);
            int totalKnown = own + enemyEst;
            if (enemyEst > 0) {
                float share = float(own) / float(std::max(1, totalKnown));
                float deficit = std::max(0.0f, 0.50f - share);
                mapSharePressure = 1.0f + std::min(0.75f, deficit * 2.4f);
            } else {
                mapSharePressure = 1.0f;
            }
            mapShareOwnMex = own;
            mapShareEnemyMexSeen = enemyEst;
            if (frame - lastMapShareLogFrame >= 900) {
                lastMapShareLogFrame = frame;
                char msbuf[190];
                std::snprintf(msbuf, sizeof(msbuf),
                              "map share: own=%d enemySeen=%d pressure=%.2f spots=%d",
                              own, enemyEst, mapSharePressure,
                              int(metalSpotsByHome.size()));
                log(msbuf);
            }
        }
        float enemyThreatPower = 0.0f, ownHomePower = 600.0f;
        for (const EnemyInfo& e : enemies) {
            if (dist2D(e.x, e.z, home[0], home[2]) < 3500.0f)
                enemyThreatPower += std::max(0.0f, e.power);
        }
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            if (dist2D(u.x, u.z, home[0], home[2]) >= 3500.0f) continue;
            if (!u.isCombat && !u.isDefense && !u.isMobileBuilder) continue;
            auto dit = defs.find(u.def);
            if (dit == defs.end() || !dit->second.canAttack) continue;
            ownHomePower += Military::combatPower(dit->second, false, u.isDefense);
        }
        float threatRatio = enemyThreatPower / std::max(600.0f, ownHomePower);
        bool frontUnderPressure = groundThreatNearBase &&
                                  enemyThreatPower > ownHomePower * 0.90f;
        spendProfile = computeSpendProfile(mIncome, eIncome, eUsage, inDanger,
                                           enemyAirKnown,
                                           nMex, nFactory + nAirFactory,
                                           metalFill, energyFill,
                                           int(pending.size()), threatRatio);
        // Derived targets from real income/factory counts so production and
        // economy scale continuously instead of stopping at small fixed caps.
        // Actual production buildings and converter mix. Previously nFactory
        // counted air/naval/T2 factories too, so desiredFactories stopped
        // scaling land T1 production as soon as the first T2/air plant existed.
        int nProduction = 0, nBasicConverter = 0, nAdvConverter = 0;
        for (const UnitInfo& u : ownUnits) {
            if (isManufacturingDef(u.def)) nProduction++;
            if (u.def == converterDef) nBasicConverter++;
            else if (u.def == advConverterDef) nAdvConverter++;
        }
        int nCtors = 0, nArmyMobile = 0;
        int nShield = 0, nShieldPending = pendingCount(21);
        for (const UnitInfo& u : ownUnits) {
            if (isConstructionUnit(u)) nCtors++;
            if (!u.beingBuilt && u.isCombat) nArmyMobile++;
            if (shieldDef >= 0 && u.def == shieldDef) nShield++;
        }

        // Factory targets scale with real metal income. One T1 land lab at
        // start; add production lines much earlier than before (the opponent
        // logs show 2-4 production buildings per faction by 10-14 min).
        // Factory nano support floors (T1 2, T2/air 4, gantry 9) measured in
        // reach of each plant, including plants still under construction.
        auto factoryNanoDeficit = [&]() -> int {
            if (nanoDef < 0) return 0;
            int deficit = 0;
            for (const UnitInfo& f : ownUnits) {
                if (!f.isFactory || f.isMobileBuilder) continue;
                int need = 2;
                if (f.def == advFactoryDef || f.def == gantDef) need = (f.def == gantDef) ? 9 : 4;
                else if (f.def == airFactoryDef || f.def == advAirFactoryDef) need = 4;
                else if (f.def == navalFactoryDef || f.def == hoverFactoryDef) need = 2;
                // Nano build range is around 400 elmos; use 0.9x for reach.
                float reach = 390.0f;
                if (f.def == advFactoryDef && advNanoDef >= 0) {
                    auto nd = defs.find(advNanoDef);
                    if (nd != defs.end() && nd->second.buildDistance > 0)
                        reach = std::max(reach, nd->second.buildDistance * 0.9f);
                }
                int have = 0;
                for (const UnitInfo& v : ownUnits) {
                    if ((v.def == nanoDef || v.def == advNanoDef) && !v.beingBuilt &&
                        dist2D(v.x, v.z, f.x, f.z) <= reach) have++;
                }
                for (const Pending& q : pending) {
                    if (q.kind == 6 && dist2D(q.x, q.z, f.x, f.z) <= reach) have++;
                }
                if (have < need) deficit += (need - have);
            }
            return deficit;
        };
        // On large maps with many metal spots a full bank should turn into
        // production capacity immediately instead of idling behind one lab.
        // Extra T1 lines stay gated on a working mex count and real metal
        // fill; small maps keep the one-starter-lab discipline.
        bool t2Ready = false;
        for (const UnitInfo& x : ownUnits)
            if (x.def == advFactoryDef && !x.beingBuilt) { t2Ready = true; break; }
        // Startup scaling: one land lab supported by construction turrets
        // rather than a second T1 production line. Extra T2 capacity unlocks
        // later only through the advanced factory gate below.
        int desiredFactories = 1;
        // T2 timing: in normal games the opening economy (several nanos,
        // converters, advanced power and extractors) comes first, then the
        // first T2 lab is ordered around 6:30 and finishes near 8:30. Seeing
        // enemy heavy tech still pulls the lab forward to the 3:00 emergency
        // gate so we do not fall behind an early tech switch.
        int t2GateFrame = enemyTechSeen ? 3 * 60 * 30 : 6 * 60 * 30;
        int availableSpots = int(metalSpotsByHome.size());
        float gateMetalNow = (cb->Economy_getCurrent && metalId >= 0)
                                 ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
        float gateReclaimable = 0.0f;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            auto gd = defs.find(u.def);
            if (gd == defs.end()) continue;
            if (u.def == factoryDef) gateReclaimable += gd->second.costMetal * 0.6f;
            else if (u.def == solarDef || u.def == windDef || u.def == energyDef)
                gateReclaimable += gd->second.costMetal * 0.45f;
        }
        bool t2BankReady = gateMetalNow + gateReclaimable >= 1000.0f;
        bool t2OpeningReady =
            (nanoDef < 0 || (nNano + pendNano) >= 2) &&
            (converterDef < 0 || (nConverter + pendConverter) >= 1) &&
            ((defenseDef < 0 && aaDef < 0) ||
             (nDefense + pendDef + nAA + pendAA) >= 2) &&
            t2BankReady && eIncome >= 300.0f &&
            (mexDef < 0 || (nMex + pendMex) >= std::min(3, std::max(1, availableSpots)));
        bool t2Emergency = enemyTechSeen && frame >= t2GateFrame && effIncome >= 20.0f &&
                           nFactory >= 1 &&
                           (defenseDef < 0 || (nDefense + pendDef) >= 1);
        bool t2Safe = !frontUnderPressure ||
                      enemyThreatPower < 220.0f ||
                      ownHomePower > enemyThreatPower * 1.25f;
        bool t2Unlocked = (t2Emergency && (!frontUnderPressure || enemyTechSeen)) ||
            (frame >= t2GateFrame && effIncome >= 20.0f && nFactory >= 1 &&
             t2OpeningReady && t2Safe);
        if (frame >= t2GateFrame - 900 &&
            frame - lastT2ValueLogFrame >= 600) {
            lastT2ValueLogFrame = frame;
            char t2vbuf[210];
            float t2Derived = std::min(1.0f,
                effIncome / 60.0f * 0.30f +
                float(nAdvMex + nNano) / 10.0f * 0.30f +
                (t2Safe ? 0.25f : 0.0f) +
                (nFusion >= 1 ? 0.15f : 0.0f));
            std::snprintf(t2vbuf, sizeof(t2vbuf),
                          "t2 value: unlocked=%d safe=%d threat=%.0f ownHome=%.0f upgradable=%d income=%.0f derived=%.2f displaced=%.3f energyPrice=%.4f",
                          int(t2Unlocked), int(t2Safe), enemyThreatPower,
                          ownHomePower, std::max(0, nMex - nAdvMex), effIncome,
                          t2Derived, displacedRate, energyPrice);
            log(t2vbuf);
        }
        int desiredAdvFactories = 0;
        if (advFactoryDef >= 0 && nFactory >= 1 && effIncome >= 18.0f && t2Unlocked) {
            desiredAdvFactories = 1;
            // Extra T2 labs are expensive; only add them once actual extractor
            // upgrades and fusion/nano capacity exist (no second tech lab while
            // the land extractors are still unupgraded).
            if (nFusion >= 1 && nNano >= 4 && effIncome >= 110.0f &&
                (nAdvMex >= std::min(2, std::max(1, nMex)) || nMex <= 1))
                desiredAdvFactories = 2;
            if (nFusion >= 2 && nNano >= 10 && effIncome >= 230.0f &&
                (nAdvMex >= std::min(4, std::max(1, nMex)) || nMex <= 2))
                desiredAdvFactories = 3;
            if (nFusion >= 4 && nNano >= 16 && effIncome >= 400.0f &&
                (nAdvMex >= std::min(8, std::max(1, nMex)) || nMex <= 4))
                desiredAdvFactories = 4;
        }
        // Scale energy with the real load: cheap wind turbines are strongest
        // on high-wind maps, while converters need many turbines' worth of
        // energy. Emergency deficit handling still builds power immediately.
        int desiredEnergy = preferWind
                                ? 8 + nProduction + nNano / 4 + nBasicConverter / 2 +
                                      std::min(10, int(std::max(0.0f, mIncome) / 25.0f)) +
                                      (inDanger ? 2 : 0)
                                : 6 + nProduction + nNano / 4 + nBasicConverter / 2 +
                                      std::min(10, int(std::max(0.0f, mIncome) / 20.0f)) +
                                      (inDanger ? 2 : 0);
        desiredEnergy = std::min(desiredEnergy, preferWind ? 32 : 24);
        // Once a T2 lab stands and any T2 power source is available, stop
        // growing the T1 wind/solar grid. T1 power was the main land hog in
        // the limited-space 8v8 game (250+ turbines before T2 replacements).
        bool haveT2PowerDef = advEnergyDef >= 0 || fusionDef >= 0 || advancedFusionDef >= 0;
        int t2PowerNow = nAdvEnergy + nFusion + nAdvFusionNow +
                         pendAdvEnergy + pendFusion + pendAdvFusion;
        bool t2PowerSwitch = t2Ready && haveT2PowerDef && t2PowerNow > 0;
        bool t2ConvSwitch = t2PowerSwitch && advConverterDef >= 0;
        if (t2PowerSwitch) desiredEnergy = std::min(desiredEnergy, 8);
        // Startup/early energy guidance: high-wind maps build about ten
        // turbines (plus storage for spikes); low-wind maps anchor on 3-4
        // solar/tidal/geothermal generators first.
        bool t2BankPhaseNow = advFactoryDef >= 0 && advMexDef >= 0 &&
                              (nAdvFactory >= 1 || pendAdvFactory > 0);
        if (!t2PowerSwitch && nFactory >= 1) {
            int earlyEnergyFloor = 0;
            if (frame < 8 * 60 * 30) {
                if (preferWind && desiredEnergy < 10) desiredEnergy = 10;
                if (!preferWind && nEnergy + pendEnergy < 4)
                    desiredEnergy = std::max(desiredEnergy,
                                             (nEnergy + pendEnergy >= 3) ? 4 : 3);
            }
            (void)earlyEnergyFloor;
        }
        if (t2BankPhaseNow && !t2PowerSwitch)
            desiredEnergy = std::min(desiredEnergy, preferWind ? 6 : 3);
        desiredEnergy = std::min(desiredEnergy, preferWind ? 32 : 24);
        int nEnergyStorageNow = 0, nMetalStorageNow = 0;
        if (energyStorageDef >= 0 || metalStorageDef >= 0) {
            for (const UnitInfo& u : ownUnits) {
                if (u.def == energyStorageDef && energyStorageDef >= 0) nEnergyStorageNow++;
                if (u.def == metalStorageDef && metalStorageDef >= 0) nMetalStorageNow++;
            }
            for (const Pending& q : pending) {
                if (q.defId == energyStorageDef && energyStorageDef >= 0) nEnergyStorageNow++;
                if (q.defId == metalStorageDef && metalStorageDef >= 0) nMetalStorageNow++;
            }
        }
        int desiredEnergyStorage = 0;
        if (energyStorageDef >= 0 && nFactory >= 1 && !t2PowerSwitch) {
            if (preferWind) {
                if (nEnergy + pendEnergy >= 4) desiredEnergyStorage = 1;
                if (mIncome >= 80.0f && nEnergy >= 10) desiredEnergyStorage = 2;
            } else if (nEnergy + pendEnergy >= 3) {
                desiredEnergyStorage = 1;
            }
        }
        int desiredMetalStorage = 0;
        if (metalStorageDef >= 0 && nFactory >= 1 &&
            (metalFill > 0.72f || (advFactoryDef >= 0 &&
                (nAdvFactory + pendAdvFactory) >= 1 && metalFill > 0.35f)))
            desiredMetalStorage = 1;

        int farUnguarded = 0;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isExtractor) continue;
            if (dist2D(u.x, u.z, home[0], home[2]) <= 1200.0f) continue;
            bool covered = false;
            for (const UnitInfo& d : ownUnits) {
                if (isCombatDefense(d) && dist2D(d.x, d.z, u.x, u.z) < 900.0f) { covered = true; break; }
            }
            if (!covered) farUnguarded++;
        }
        int desiredDefense = 0;
        if (nFactory >= 1) {
            // A compact base wall, not a turret farm: static towers protect
            // the factory/economy core while mobile squads fight concentrated
            // pushes. Far-extractor towers are scheduled separately and do not
            // inflate the base-wall target. Scale gently with real production
            // and danger; stay small through the early game.
            desiredDefense = 2 + std::min(4, int((nMex + pendMex) / 6)) +
                             std::min(3, nProduction / 2) +
                             (mIncome >= 55.0f ? 1 : 0) +
                             (mIncome >= 140.0f ? 1 : 0) +
                             (mIncome >= 220.0f ? 2 : 0) +
                             (mIncome >= 380.0f ? 1 : 0) +
                             (enemyThreatPower >= 500.0f ? 2 : 0) +
                             (inDanger ? 2 : 0);
            desiredDefense += std::min(2, int(allyDefenseClusters.size()));
            desiredDefense = std::min(desiredDefense, 16);
        }
        // Derived defense share: value of the assets the wall protects and
        // current danger set how much of the base's metal should stand in
        // static defence, with a hard anti-spam ceiling kept by desiredDefense.
        float protectedValue = 0.0f;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            if (u.isFactory || u.isExtractor || u.isEnergy ||
                u.def == converterDef || u.def == advConverterDef ||
                u.def == fusionDef || u.def == advancedFusionDef ||
                u.def == shieldDef || u.def == nukeDef || u.def == lrpcDef) {
                auto pd = defs.find(u.def);
                if (pd != defs.end())
                    protectedValue += std::max(0.0f, pd->second.costMetal);
            }
        }
        float dangerShare = std::clamp((enemyThreatPower + (inDanger ? 800.0f : 0.0f)) /
                                           (protectedValue + 1200.0f), 0.0f, 1.0f);
        float defenseShare = 0.04f + 0.10f * dangerShare +
                             (nAdvFactory >= 1 ? 0.02f : 0.0f);
        float towerCostRef = 180.0f;
        if (defenseDef >= 0 && defs.count(defenseDef))
            towerCostRef = std::max(60.0f, defs[defenseDef].costMetal);
        int shareTowers = int(std::clamp(protectedValue * defenseShare / towerCostRef,
                                         0.0f, 16.0f));
        if (nFactory >= 1 && (inDanger || enemyThreatPower >= 500.0f))
            desiredDefense = std::max(desiredDefense,
                                      std::min(16, std::max(4, shareTowers)));
        desiredDefense = std::clamp(desiredDefense, 0, 16);
        lastDefenseShare = defenseShare;
        lastDefenseProtected = protectedValue;
        if (frame - lastDefensePlanLogFrame >= 900) {
            lastDefensePlanLogFrame = frame;
            int towersNow = 0, aaNow = 0;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt) continue;
                if (u.isDefense || u.def == defenseDef || u.def == heavyDefenseDef ||
                    u.def == eliteDefenseDef) towersNow++;
                if (u.def == aaDef || u.def == heavyAADef || u.def == eliteAADef) aaNow++;
            }
            char dpbuf[240];
            std::snprintf(dpbuf, sizeof(dpbuf),
                          "defense plan: protected=%.0f danger=%.0f share=%.2f shareTowers=%d desired=%d towers=%d aa=%d",
                          protectedValue, enemyThreatPower, defenseShare, shareTowers,
                          desiredDefense, towersNow, aaNow);
            log(dpbuf);
        }
        int desiredAdvEnergy = 0;
        if (advEnergyDef >= 0 && nProduction >= 1 && effIncome >= 22.0f) {
            int a = 1;
            for (float th : {22.0f, 38.0f, 55.0f, 75.0f, 100.0f, 130.0f, 165.0f,
                             205.0f, 255.0f, 315.0f, 385.0f, 470.0f, 580.0f, 700.0f}) {
                if (effIncome >= th) a++;
            }
            a += std::min(18, int(std::max(0.0f, effIncome) / 48.0f));
            desiredAdvEnergy = std::min(24, a);
        }
        int desiredGant = 0;
        float gantCost = 0.0f;
        if (gantDef >= 0) {
            auto gdit = defs.find(gantDef);
            if (gdit != defs.end()) gantCost = gdit->second.costMetal;
        }
        float gantCarryIncome = std::max(160.0f, gantCost / 40.0f);
        if (gantDef >= 0 && advFactoryDef >= 0 && nAdvFactory >= 1 &&
            (nFusion >= 2 || nAdvFusionNow >= 1) && nNano >= 8 &&
            effIncome >= gantCarryIncome && effIncome >= 140.0f) {
            desiredGant = 1;
            if ((nFusion >= 3 || nAdvFusionNow >= 1) && nNano >= 16 && effIncome >= 300.0f)
                desiredGant = 2;
            if ((nFusion >= 5 || nAdvFusionNow >= 2) && nNano >= 24 && effIncome >= 480.0f)
                desiredGant = 3;
        }
        float airFactoryIncome = enemyAirKnown ? 12.0f : 50.0f;
        int desiredAirFactory = 0;
        bool haveAnyAirUnit = false;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || !u.isCombat) continue;
            auto adit = defs.find(u.def);
            if (adit != defs.end() && adit->second.isAir &&
                !adit->second.isBuilder) { haveAnyAirUnit = true; break; }
        }
        // Air plant valuation: expected marginal yield from air constructors,
        // strike wing vs enemy economy and fighters vs observed enemy air.
        float airPlantValue = effIncome * 0.020f + float(enemyAir) * 6.0f +
                              float(rememberedEnemyAirCount()) * 3.0f +
                              (haveAnyAirUnit ? 14.0f : 0.0f) -
                              float(enemyAAseenCount()) * 2.0f;
        bool airPlantPayback =
            (enemyAirKnown && nFactory >= 1 && effIncome >= airFactoryIncome) ||
            (t2Ready && nFactory >= 1 && effIncome >= airFactoryIncome &&
             metalFill >= 0.60f) ||
            (haveAnyAirUnit && nAirFactory == 0 && effIncome >= 12.0f);
        if (airFactoryDef >= 0 && nFactory >= 1 &&
            airPlantPayback && (t2Ready || enemyAirKnown)) {
            // Against no enemy air, keep one late plant so air strikes remain
            // available without diverting the early metal from land production.
            desiredAirFactory = std::min(3,
                1 + ((enemyAirKnown && effIncome >= 100.0f) || effIncome >= 420.0f ? 1 : 0) +
                    (effIncome >= 650.0f ? 1 : 0));
        }
        if (frame - lastAirPlantLogFrame >= 900) {
            lastAirPlantLogFrame = frame;
            char apbuf[200];
            std::snprintf(apbuf, sizeof(apbuf),
                          "air plant value: value=%.1f income=%.0f enemyAir=%d mem=%d aaSeen=%d desired=%d plants=%d",
                          airPlantValue, effIncome, enemyAir, enemyAirMem,
                          enemyAAseenCount(), desiredAirFactory, nAirFactory);
            log(apbuf);
        }
        int desiredAdvAirFactory = 0;
        if (advAirFactoryDef >= 0 && nAdvFactory >= 1 && nAirFactory >= 1 &&
            nFusion >= 1) {
            float advAirGate = enemyAirKnown ? 140.0f : 200.0f;
            if (effIncome >= advAirGate)
                desiredAdvAirFactory = std::min(2, 1 + (effIncome >= 340.0f ? 1 : 0));
        }
        // Fusion is a huge commitment (thousands of metal/energy); on windy
        // maps cheap turbines scale first. Match opponent first-fusion timing
        // (roughly 10-15 min and 150-300 metal/s), not minute 3.
        int desiredFusion = 0;
        if (fusionDef >= 0 && nAdvFactory >= 1) {
            float fusionStart = preferWind ? 120.0f : 135.0f;
            // A large extractor-upgrade backlog pays for fusion sooner.
            int upgradableMex = std::max(0, nMex - nAdvMex);
            fusionStart = std::max(120.0f, fusionStart -
                                            std::min(35.0f, float(upgradableMex) * 3.5f));
            // Expensive non-upgrade projects pay for the extractor-upgrade
            // stream they displace while T2 builders are available.
            if (upgradeBacklog > 0 && nAdvMex > 0)
                fusionStart *= 1.0f + displacedRate * 0.8f;
            if (effIncome >= fusionStart) {
                desiredFusion = 1 + (effIncome >= fusionStart * 1.15f ? 1 : 0) +
                                (effIncome >= fusionStart * 1.45f ? 1 : 0) +
                                (effIncome >= fusionStart * 1.85f ? 1 : 0) +
                                (effIncome >= fusionStart * 2.35f ? 1 : 0) +
                                (effIncome >= fusionStart * 3.00f ? 1 : 0);
                desiredFusion = std::min(desiredFusion, 6);
            }
        }
        bool advFusionCapable = advancedFusionDef >= 0 &&
            (nAdvFusionNow > 0 || pendAdvFusion > 0 ||
             anyBuilderCanBuild(advancedFusionDef));
        // Heavy build power: 20+ construction turrets or roughly 4000 BP
        // before starting the advanced fusion reactor loop.
        float totalBuildPowerNow = 0.0f;
        int turretCountNow = nNano;
        if (advNanoDef >= 0) {
            for (const UnitInfo& u : ownUnits)
                if (u.def == advNanoDef) turretCountNow++;
            for (const Pending& q : pending)
                if (q.defId == advNanoDef) turretCountNow++;
        }
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            auto bd = defs.find(u.def);
            if (bd == defs.end()) continue;
            bool builderUnit = isConstructionUnit(u) || u.def == nanoDef ||
                               u.def == advNanoDef || u.isMobileBuilder;
            if (!builderUnit) continue;
            float bs = bd->second.buildSpeed;
            if (u.def == nanoDef || u.def == advNanoDef)
                bs = std::max(bs, 200.0f);
            totalBuildPowerNow += std::max(0.0f, bs);
        }
        bool afusBuildPowerReady = turretCountNow >= 20 ||
                                   totalBuildPowerNow >= 4000.0f;
        int desiredAdvFusion = 0;
        float advFusionStart = 200.0f;
        bool fusionSteppingReady = nFusion + pendFusion >= 2 &&
                                   (nAdvConverter >= 2 || nFusion >= 3) &&
                                   afusBuildPowerReady;
        if (advancedFusionDef >= 0 && advFusionCapable && nAdvFactory >= 1 &&
            fusionDef >= 0 && fusionSteppingReady) {
            float afCost = defs[advancedFusionDef].costMetal;
            if (afCost > 1.0f) advFusionStart = std::max(200.0f, afCost / 45.0f);
            if (upgradeBacklog > 0 && nAdvMex > 0)
                advFusionStart *= 1.0f + displacedRate * 0.6f;
            if (effIncome >= advFusionStart) {
                desiredAdvFusion = 1 + (effIncome >= advFusionStart * 1.5f ? 1 : 0) +
                                   (effIncome >= advFusionStart * 2.2f ? 1 : 0) +
                                   std::min(4, int(std::max(0.0f, effIncome - advFusionStart) / 250.0f));
                desiredAdvFusion = std::min(desiredAdvFusion, 8);
            }
        }
        // Late power phase: advanced fusion replaces basic solar/fusion growth.
        // Existing lower-tier generators stay until reclaimed/replaced, but no
        // new basic fusion or advanced solar is added beyond a small reserve.
        bool latePowerPhase = desiredAdvFusion > 0 || nAdvFusionNow > 0 || pendAdvFusion > 0;
        if (latePowerPhase) {
            desiredAdvEnergy = std::min(desiredAdvEnergy, 4);
            desiredFusion = std::min(desiredFusion, 1);
        }
        if (t2PowerSwitch && (energyLow || powerDeficit)) {
            if (latePowerPhase && advancedFusionDef >= 0 && advFusionCapable) {
                if (desiredAdvFusion <= nAdvFusionNow + pendAdvFusion)
                    desiredAdvFusion = std::min(8, nAdvFusionNow + pendAdvFusion + 1);
            } else {
                if (desiredAdvEnergy <= nAdvEnergy + pendAdvEnergy &&
                    nAdvEnergy + pendAdvEnergy < 24)
                    desiredAdvEnergy = nAdvEnergy + pendAdvEnergy + 1;
                if (fusionDef >= 0 && (nAdvEnergy + pendAdvEnergy) >= 1 &&
                    desiredFusion <= nFusion + pendFusion &&
                    nFusion + pendFusion < 8)
                    desiredFusion = nFusion + pendFusion + 1;
            }
        }
        int desiredNavalFactory = (navalFactoryDef >= 0 && hasWaterNear && nProduction >= 1 &&
                                   nAdvFactory >= 1 && effIncome >= 65.0f)
                                      ? std::min(3, 1 + (effIncome >= 220.0f ? 1 : 0) +
                                                     (effIncome >= 420.0f ? 1 : 0))
                                      : 0;
        int desiredHoverFactory = (hoverFactoryDef >= 0 && hoverCtorDef >= 0 && hasWaterNear &&
                                   nFactory >= 1 && nAdvFactory >= 1 && effIncome >= 25.0f) ? 1 : 0;
        int nHoverFactory = 0;
        if (hoverFactoryDef >= 0)
            for (const UnitInfo& u : ownUnits) if (u.def == hoverFactoryDef) nHoverFactory++;
        bool energySurplus = !energyLow && eIncome > eUsage + 1.5f &&
                             (eStorage <= 0.0f || eCur > eStorage * 0.15f);
        // Converter count from actual surplus energy and the capacity of one
        // basic converter, not a flat income-scaled count. Standing/pending
        // converters are already reflected in the economy usage, so the target
        // self-corrects as conversion starts.
        float baseConvCap = 70.0f;
        if (converterDef >= 0) {
            auto cit = defs.find(converterDef);
            if (cit != defs.end() && cit->second.converterCapacity > 1.0f)
                baseConvCap = cit->second.converterCapacity;
        }
        float convCap = baseConvCap;
        int convLimit = 32;
        if (t2ConvSwitch) {
            auto ait = defs.find(advConverterDef);
            if (ait != defs.end() && ait->second.converterCapacity > 1.0f)
                convCap = ait->second.converterCapacity;
            convLimit = 16;
        }
        float pendingEnergyMake = 0.0f;
        float pendingConvCap = 0.0f;
        for (const Pending& q : pending) {
            auto qd = defs.find(q.defId);
            if (qd == defs.end()) continue;
            const DefInfo& qdi = qd->second;
            if (q.kind == 1 || q.kind == 9 || q.kind == 13) {
                float em = qdi.energyMake;
                if (em <= 0.01f) em = std::max(0.0f, -qdi.energyUpkeep);
                if (em <= 0.01f && qdi.windGen > 0.01f) em = qdi.windGen * avgWind;
                pendingEnergyMake += std::max(0.0f, em);
            }
            if (q.kind == 14)
                pendingConvCap += std::max(0.0f, qdi.converterCapacity);
        }
        int convHave = t2ConvSwitch ? nAdvConverter : (nBasicConverter + nAdvConverter);
        float energyAvailable = freeEnergyEma + pendingEnergyMake * 0.70f -
                                pendingConvCap * 0.60f;
        if (frame - lastEnergyMarketLogFrame >= 600) {
            lastEnergyMarketLogFrame = frame;
            char embuf[220];
            std::snprintf(embuf, sizeof(embuf),
                          "energy market: excess=%.1f pendingGen=%.1f pendingConv=%.1f deficit=%.1f price=%.4f upgradeBacklog=%d pendingUp=%d displaced=%.3f",
                          energyAvailable, pendingEnergyMake, pendingConvCap,
                          energyDeficit, energyPrice, upgradeBacklog,
                          pendingMex2S, displacedRate);
            log(embuf);
        }
        float availForConverters = 0.0f;
        if (!energyLow)
            availForConverters = std::max(0.0f, energyAvailable);
        int desiredConvertersCap = 0;
        if (availForConverters > 0.0f) {
            desiredConvertersCap = Economy::converterTarget(availForConverters, convCap, convLimit);
            if (desiredConvertersCap == 1 && availForConverters < convCap * 0.5f &&
                convHave > 0)
                desiredConvertersCap = 0;
        }
        bool allowConverter = desiredConvertersCap > 0 ||
                              (convHave < 2 && nProduction >= 1 &&
                               mIncome >= 8.0f &&
                               (eStorage <= 0.0f || eCur > eStorage * 0.15f) &&
                               (freeEnergyEma > 2.0f || eIncome > eUsage * 1.15f + 2.0f));
        int desiredAntinuke = (antinukeDef >= 0 && nAdvFactory >= 1 && effIncome >= 65.0f)
                                  ? 1 + std::min(4, enemyNukes / 2 + (enemyNukes > 0 ? 1 : 0)) +
                                        (effIncome >= 300.0f ? 1 : 0)
                                  : 0;
        int desiredNuke = 0;
        if (nukeDef >= 0 && nAdvFactory >= 1 && nFusion >= 2 && nNano >= 8 &&
            energySurplus &&
            effIncome >= std::max(180.0f, defs[nukeDef].costMetal / 45.0f) &&
            eIncome > eUsage + 25.0f) {
            desiredNuke = std::min(12, 1 + (effIncome >= 320.0f ? 1 : 0) +
                                        (effIncome >= 520.0f ? 1 : 0) +
                                        (effIncome >= 800.0f ? 1 : 0) +
                                        std::min(5, int(std::max(0.0f, effIncome - 500.0f) / 200.0f)));
        }
        int desiredLRPC = 0;
        if (lrpcDef >= 0 && nAdvFactory >= 1 && nFusion >= 1 && nNano >= 6 &&
            effIncome >= std::max(160.0f, defs[lrpcDef].costMetal / 60.0f)) {
            desiredLRPC = std::min(6, 1 + (effIncome >= 260.0f ? 1 : 0) +
                                        (effIncome >= 400.0f ? 1 : 0) +
                                        (effIncome >= 600.0f ? 1 : 0) +
                                        std::min(3, int(std::max(0.0f, effIncome - 450.0f) / 150.0f)));
        }
        int desiredAA = 0;
        if (nFactory >= 1) {
            // Base cover grows with production spread; enemy air adds a much
            // stronger response than the old 9-tower cap (the 8v8 log was
            // wiped with 9 AA while facing 5-15 aircraft and 15 extractors,
            // 38 nano towers and 9 factories spread across the map).
            desiredAA = 1 + std::min(4, nProduction / 4) +
                        (nAdvFactory >= 1 ? 1 : 0) + (inDanger ? 2 : 0);
            if (enemyAirNear > 0 || enemyAir > 0) {
                desiredAA += 2 + std::min(14, (enemyAir * 2 + enemyAirNear) / 2 +
                                                 nProduction / 3);
            }
            desiredAA = std::min(desiredAA, 28);
        }
        // Build-power towers: scale with real production buildings and income
        // but avoid the old overbuild of 10+ nanos while still on one lab.
        int desiredNano = 0;
        if (nanoDef >= 0 && nFactory >= 1 && mIncome >= 5.0f) {
            // Build-power grows with production and income: the competing
            // logs show a dozen basic towers before T2 and over twenty later,
            // because many towers both speed factories and act as a repair
            // pool. Gate on real income so low-econ maps do not overbuild.
            desiredNano = 4 + std::min(10, nProduction) +
                          int(std::clamp(mIncome, 0.0f, 480.0f) / 18.0f) +
                          (nAdvFactory >= 1 ? 4 : 0);
            if (nFusion >= 1) desiredNano += 2;
            if (nFusion >= 3) desiredNano += 4;
            if (nAdvFusionNow >= 1) desiredNano += 4;
            if (nGant + nLRPC >= 1 && mIncome >= 120.0f) desiredNano += 1;
            if (pendNuke > 0) desiredNano += 1;
            if (nNuke > 0) desiredNano += 2;
            // Build-power rule: roughly one Construction Turret per 100 E/s
            // and per 5 metal/s.
            int bpByEnergy = int(std::max(0.0f, eIncome) / 100.0f);
            int bpByMetal = int(std::max(0.0f, mIncome) / 5.0f);
            desiredNano = std::max(desiredNano,
                                   std::min(40, std::max(bpByEnergy, bpByMetal)));
            desiredNano = std::min(desiredNano, 40);
        }
        int nAdvNano = 0, pendAdvNano = 0;
        if (advNanoDef >= 0) {
            for (const UnitInfo& u : ownUnits) if (u.def == advNanoDef) nAdvNano++;
            for (const Pending& p : pending)
                if (p.kind == 6 && p.defId == advNanoDef) pendAdvNano++;
        }
        int desiredAdvNano = (advNanoDef >= 0 && nAdvFactory >= 1 && mIncome >= 55.0f)
                                 ? std::min(18, 1 + int(std::max(0.0f, mIncome - 55.0f) / 45.0f))
                                 : 0;
        // One base radar is enough early; additional radars cover far outer
        // extractors only (never stack three radars on the same base spot).
        int radarTarget = (radarDef >= 0 && nProduction >= 1)
                              ? std::min(3, 1 + (nAdvFactory >= 1 && effIncome >= 140.0f ? 1 : 0) +
                                                 (effIncome >= 420.0f ? 1 : 0))
                              : 0;
        int desiredConverters = allowConverter
                                    ? std::min(convLimit, std::max(desiredConvertersCap,
                                                             convHave < 1 ? 1 : 0))
                                    : 0;
        // Avoid early wind/solar converter traps: only one or two T1
        // converters to absorb overflow before T2 advanced converters.
        if (!t2ConvSwitch) desiredConverters = std::min(desiredConverters, 2);
        int desiredJammer = (jammerDef >= 0 && nFactory >= 1 && mIncome >= 18.0f)
                                ? 1 + (mIncome >= 35.0f ? 1 : 0) + (mIncome >= 80.0f ? 1 : 0) +
                                      (mIncome >= 160.0f ? 1 : 0) + (mIncome >= 320.0f ? 1 : 0)
                                : 0;
        desiredJammer = std::min(desiredJammer, 4);

        // Until the first T2 lab is complete keep basic eco/AA caps in place
        // (including while the lab is under construction) so a quick lab
        // start does not unlock a burst of extra basic generators.
        if (nAdvFactory < 1) {
            desiredEnergy = std::min(desiredEnergy, 10);
            desiredAdvEnergy = std::min(desiredAdvEnergy, 12);
            // Keep the early wall compact (4 ground + 2 AA by the opening
            // plan) unless a real enemy push is already near the base.
            int earlyWallCap = (enemyThreatPower >= 500.0f || inDanger) ? 6 : 4;
            desiredDefense = std::min(desiredDefense, earlyWallCap);
            desiredAA = std::min(desiredAA, 4);
            desiredNano = std::min(desiredNano, 12);
            desiredConverters = std::min(desiredConverters, 10);
            desiredJammer = std::min(desiredJammer, 1);
        }
        bool allowBasicPower = !t2PowerSwitch;
        if (!allowBasicPower && (powerDeficit || energyLow) &&
            eIncome < eUsage * 1.03f + 2.0f &&
            (nEnergy + pendEnergy) < 32) {
            // T2 power is online but the grid is still genuinely short while
            // production keeps growing; let cheap T1 power bridge the gap.
            allowBasicPower = true;
        }

        auto tryMex = [&](const UnitInfo& builder) -> bool {
            if (mexDef < 0 || !canBuilderBuild(builder.def, mexDef)) return false;
            bool isCom = defs[builder.def].name.find("com") != std::string::npos;
            bool isHover = (hoverCtorDef >= 0 && builder.def == hoverCtorDef);
            bool isAirBuilder = false;
            bool amphibious = false;
            auto bdit = defs.find(builder.def);
            if (bdit != defs.end()) {
                isAirBuilder = bdit->second.isAir;
                amphibious = bdit->second.maxWaterDepth >= 100.0f;
            }
            bool waterCapable = isWaterOnlyDef(builder.def) || isHover || isAirBuilder || amphibious;
            bool landOnly = !waterCapable;
            bool preferIsland = waterCapable;
            int spot = -1;
            float builderSpeed = 30.0f;
            if (bdit != defs.end()) builderSpeed = std::max(8.0f, bdit->second.speed);
            findUnclaimedSpot(builder.x, builder.z, isCom, spot, landOnly, preferIsland,
                              isAirBuilder, builderSpeed);
            if (spot < 0) return false;
            float x = spotX(spot), z = spotZ(spot);
            snapBuildPos(mexDef, x, z);
            if (!canBuildAt(mexDef, x, z)) return false;
            if (!issueBuild(builder.id, mexDef, x, z, false)) return false;
            queueSite(mexDef, x, z, frame, spot, 0, builder.id);
            return true;
        };

        auto tryMexUpgrade = [&](const UnitInfo& builder) -> bool {
            if (advMexDef < 0 || nAdvFactory < 1) return false;
            if (!canBuilderBuild(builder.def, advMexDef)) return false;
            const UnitInfo* target = nullptr;
            float bestD = 1e30f;
            for (const UnitInfo& u : ownUnits) {
                if (u.def != mexDef || u.beingBuilt) continue;
                bool already = false;
                for (const Pending& p : pending) {
                    if (p.kind == 12 && dist2D(p.x, p.z, u.x, u.z) < 100.0f) { already = true; break; }
                }
                if (already) continue;
                // A failed upgrade site is skipped for a while so we try a
                // different extractor instead of retrying the same blocked one.
                bool recentlyFailed = false;
                for (const FailedSite& fs : failedSites) {
                    if (fs.defId != advMexDef) continue;
                    if (frame < fs.untilFrame && dist2D(fs.x, fs.z, u.x, u.z) < 140.0f) {
                        recentlyFailed = true;
                        break;
                    }
                }
                if (recentlyFailed) continue;
                // Another allied AI may already be upgrading this extractor
                // (its under-construction nanoframe is reported as neutral),
                // so skip contests and avoid dropping orders onto nanoframes.
                bool contestedByOther = false;
                for (const auto& ep : otherTeamExtractors) {
                    if (dist2D(ep.first, ep.second, u.x, u.z) < 100.0f) {
                        contestedByOther = true;
                        break;
                    }
                }
                if (contestedByOther) continue;
                // u.x/u.z are the extractor's canonical base position (not
                // the AI callback's model midPos), recovered from its metal
                // spot in collectUnits(). BAR's Deny-Invalid-Mex-Orders gadget
                // requires the build command position to match the existing
                // mex's base position exactly. The T1 extractor already stands
                // on valid ground, so do not reject the upgrade because the
                // larger T2 footprint relief check disagrees.
                float d = dist2D(builder.x, builder.z, u.x, u.z);
                // Allow T2 constructors to cover most of the map, not only the
                // immediate base mexes.
                if (d > 6000.0f) continue;
                if (d < bestD) { bestD = d; target = &u; }
            }
            if (!target) return false;
            float ax = target->x, az = target->z;
            if (!issueBuild(builder.id, advMexDef, ax, az, false, true)) return false;
            queueSite(advMexDef, ax, az, frame, -1, 12, builder.id);
            if (frame - lastMexUpgradeLogFrame >= 300) {
                lastMexUpgradeLogFrame = frame;
                char mubuf[190];
                std::snprintf(mubuf, sizeof(mubuf),
                              "mex upgrade: %s#%d -> %s#%d at (%.0f,%.0f)",
                              defName(builder.def).c_str(), builder.id,
                              defName(target->def).c_str(), target->id, ax, az);
                log(mubuf);
            }
            return true;
        };

        auto tryEnergy = [&](const UnitInfo& builder, int forcedDef = -1,
                             bool forceBasic = false) -> bool {
            if (t2PowerSwitch && !allowBasicPower && !forceBasic) return false;
            int buildDef = forcedDef >= 0 ? forcedDef : energyDef;
            if (buildDef < 0 || !canBuilderBuild(builder.def, buildDef)) return false;
            float x = 0, z = 0;
            // Energy buildings pack tightly on their footprint pitch in blocks
            // (no per-building gap); reserved base streets and cluster aisles
            // provide the walkable lanes.
            float side = 32.0f;
            auto dit = defs.find(buildDef);
            if (dit != defs.end())
                side = float(std::max(dit->second.xsize, dit->second.zsize)) * 8.0f;
            float tightClear = std::max(16.0f, side);
            auto tryAt = [&](float cx, float cz, float maxR) {
                return findBuildSpotAround(cx, cz, buildDef, tightClear, x, z,
                                           tightClear, maxR, 32.0f, 48.0f);
            };
            float ecoX = home[0], ecoZ = home[2];
            bool haveEco = economyClusterAnchor(ecoX, ecoZ);
            bool found = false;
            float groupClear = std::max(16.0f, side);
            float groupPitch = std::ceil(groupClear / 16.0f) * 16.0f;
            if (haveEco) {
                found = findLatticeSpotAround(buildDef, ecoX, ecoZ, groupClear, x, z,
                                              620.0f, groupPitch);
                if (!found) found = tryAt(ecoX, ecoZ, 620.0f);
                if (!found) found = tryAt(home[0], home[2], 1000.0f);
            } else {
                found = findLatticeSpotAround(buildDef, home[0], home[2], groupClear, x, z,
                                              950.0f, groupPitch);
                if (!found) found = tryAt(home[0], home[2], 950.0f);
            }
            if (!found) {
                // Pack against existing/planned energy buildings nearest home.
                std::vector<std::pair<float, float>> anchors;
                for (const UnitInfo& u : ownUnits) {
                    if ((u.def == buildDef || u.def == energyDef || u.def == solarDef ||
                         u.def == windDef) && !u.beingBuilt)
                        anchors.push_back({u.x, u.z});
                }
                for (const Pending& p : pending) {
                    if (p.kind == 1) anchors.push_back({p.x, p.z});
                }
                std::sort(anchors.begin(), anchors.end(), [&](const auto& a, const auto& b) {
                    return dist2D(a.first, a.second, home[0], home[2]) <
                           dist2D(b.first, b.second, home[0], home[2]);
                });
                int tried = 0;
                for (const auto& a : anchors) {
                    if (tried++ >= 8) break;
                    if (tryAt(a.first, a.second, 620.0f)) { found = true; break; }
                }
            }
            if (!found) return false;
            if (!issueBuild(builder.id, buildDef, x, z, false)) return false;
            queueSite(buildDef, x, z, frame, -1, 1, builder.id);
            return true;
        };

        auto tryStorage = [&](const UnitInfo& builder, int defId, int kind) -> bool {
            if (defId < 0 || !canBuilderBuild(builder.def, defId)) return false;
            float x = 0.0f, z = 0.0f;
            float side = 48.0f;
            if (auto dit = defs.find(defId); dit != defs.end())
                side = float(std::max(dit->second.xsize, dit->second.zsize)) * 8.0f;
            float tight = std::max(24.0f, side);
            float pitch = std::ceil(tight / 16.0f) * 16.0f;
            float ecoX = home[0], ecoZ = home[2];
            bool haveEco = economyClusterAnchor(ecoX, ecoZ);
            bool found = haveEco &&
                         findLatticeSpotAround(defId, ecoX, ecoZ, tight, x, z,
                                               760.0f, pitch);
            if (!found && haveEco)
                found = findBuildSpotAround(ecoX, ecoZ, defId, tight, x, z,
                                            tight, 760.0f, 60.0f, 90.0f);
            if (!found) found = findBuildSpot(defId, tight, x, z);
            if (!found) return false;
            if (!issueBuild(builder.id, defId, x, z, false)) return false;
            queueSite(defId, x, z, frame, -1, kind, builder.id);
            return true;
        };

        auto tryAdvEnergy = [&](const UnitInfo& builder) -> bool {
            if (advEnergyDef < 0 || !canBuilderBuild(builder.def, advEnergyDef)) return false;
            float x = 0, z = 0;
            float side = 40.0f;
            if (auto adit = defs.find(advEnergyDef); adit != defs.end())
                side = float(std::max(adit->second.xsize, adit->second.zsize)) * 8.0f;
            float tight = std::max(16.0f, side);
            float pitch = std::ceil(tight / 16.0f) * 16.0f;
            float ecoX = home[0], ecoZ = home[2];
            bool haveEco = economyClusterAnchor(ecoX, ecoZ);
            bool found = haveEco &&
                         findLatticeSpotAround(advEnergyDef, ecoX, ecoZ, tight, x, z,
                                               620.0f, pitch);
            if (!found && haveEco)
                found = findBuildSpotAround(ecoX, ecoZ, advEnergyDef, tight, x, z,
                                            tight, 620.0f, 48.0f, 72.0f);
            if (!found) found = findBuildSpot(advEnergyDef, tight, x, z);
            if (!found) return false;
            if (!issueBuild(builder.id, advEnergyDef, x, z, false)) return false;
            queueSite(advEnergyDef, x, z, frame, -1, 9, builder.id);
            return true;
        };

        auto tryFusion = [&](const UnitInfo& builder) -> bool {
            if (fusionDef < 0 || !canBuilderBuild(builder.def, fusionDef)) return false;
            float x = 0, z = 0;
            bool found = false;
            float ecoX = home[0], ecoZ = home[2];
            economyClusterAnchor(ecoX, ecoZ);
            float back = std::clamp(std::min(mapW, mapH) * 0.10f, 320.0f, 760.0f);
            float rearX = 0.0f, rearZ = 0.0f;
            bool haveRear = heavyPowerBandPoint(back, rearX, rearZ);
            for (float clearance : {160.0f, 130.0f, 105.0f}) {
                if (haveRear && findBuildSpotAround(rearX, rearZ, fusionDef, clearance,
                                                    x, z, clearance, 1100.0f, 110.0f, 160.0f)) {
                    found = true; break;
                }
                if (findBuildSpotAround(ecoX, ecoZ, fusionDef, clearance, x, z,
                                        clearance, 1000.0f, 110.0f, 160.0f)) {
                    found = true; break;
                }
                if (findBuildSpot(fusionDef, clearance, x, z)) { found = true; break; }
            }
            if (!found) return false;
            bool firstFusion = ((nFusion + pendFusion) < 2);
            if (!issueBuild(builder.id, fusionDef, x, z, false, firstFusion)) return false;
            queueSite(fusionDef, x, z, frame, -1, 13, builder.id);
            return true;
        };

        auto tryAdvFusion = [&](const UnitInfo& builder) -> bool {
            if (advancedFusionDef < 0 ||
                !canBuilderBuild(builder.def, advancedFusionDef)) return false;
            if (frame < strategicRetryFrame) return false;
            float x = 0, z = 0;
            float cl = std::max(260.0f, footprintRadius(advancedFusionDef) * 1.8f);
            float ecoX = home[0], ecoZ = home[2];
            economyClusterAnchor(ecoX, ecoZ);
            float back = std::clamp(std::min(mapW, mapH) * 0.16f, 420.0f, 1100.0f);
            float rearX = 0.0f, rearZ = 0.0f;
            bool haveRear = heavyPowerBandPoint(back, rearX, rearZ);
            bool found = false;
            for (float c : {cl, cl * 0.8f, cl * 0.65f}) {
                if (haveRear && findBuildSpotAround(rearX, rearZ, advancedFusionDef, c,
                                                    x, z, c, 2400.0f, 140.0f, 200.0f)) {
                    found = true; break;
                }
                if (findBuildSpotAround(ecoX, ecoZ, advancedFusionDef, c, x, z,
                                        c, 3200.0f, 140.0f, 180.0f)) {
                    found = true; break;
                }
                if (findBuildSpot(advancedFusionDef, c, x, z, 220.0f, 4200.0f)) {
                    found = true; break;
                }
            }
            if (!found) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            bool firstAdv = (nAdvFusionNow == 0 && pendingCount(22) == 0);
            if (!issueBuild(builder.id, advancedFusionDef, x, z, false, firstAdv))
                return false;
            queueSite(advancedFusionDef, x, z, frame, -1, 22, builder.id);
            return true;
        };

        auto tryAntinuke = [&](const UnitInfo& builder) -> bool {
            if (antinukeDef < 0 || !canBuilderBuild(builder.def, antinukeDef)) return false;
            if (frame < strategicRetryFrame) return false;
            float antiR = 700.0f;
            if (auto adit = defs.find(antinukeDef); adit != defs.end() &&
                adit->second.weaponRange > 100.0f)
                antiR = std::clamp(adit->second.weaponRange, 400.0f, 1200.0f);
            // Place anti-nukes where they cover the highest-value base
            // buildings not already covered by another anti-nuke system.
            auto uncoveredAntiValue = [&](float cx, float cz) -> float {
                float total = 0.0f;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt || u.def == antinukeDef) continue;
                    auto udit = defs.find(u.def);
                    if (udit == defs.end() || udit->second.speed > 1.0f) continue;
                    if (dist2D(u.x, u.z, cx, cz) > antiR) continue;
                    bool covered = false;
                    for (const UnitInfo& v : ownUnits) {
                        if (v.beingBuilt || v.def != antinukeDef) continue;
                        if (dist2D(v.x, v.z, u.x, u.z) <= antiR) { covered = true; break; }
                    }
                    if (!covered) {
                        for (const Pending& q : pending) {
                            if (q.kind == 17 && q.defId == antinukeDef &&
                                dist2D(q.x, q.z, u.x, u.z) <= antiR) {
                                covered = true; break;
                            }
                        }
                    }
                    if (covered) continue;
                    float w = std::max(40.0f, udit->second.costMetal);
                    if (u.isFactory || u.def == fusionDef ||
                        u.def == advancedFusionDef || u.def == lrpcDef ||
                        u.def == nukeDef || u.def == shieldDef)
                        w *= 1.4f;
                    total += w;
                }
                return total;
            };
            struct AntiCand { float x, z, score; };
            std::vector<AntiCand> cands;
            auto addAntiCand = [&](float cx, float cz) {
                cx = clampMapX(cx, 160.0f);
                cz = clampMapZ(cz, 160.0f);
                for (const AntiCand& e : cands) {
                    if (dist2D(e.x, e.z, cx, cz) < 140.0f) return;
                }
                cands.push_back({cx, cz, uncoveredAntiValue(cx, cz)});
            };
            float facX = home[0], facZ = home[2];
            float ecoX = home[0], ecoZ = home[2];
            if (factoryClusterAnchor(facX, facZ)) addAntiCand(facX, facZ);
            if (economyClusterAnchor(ecoX, ecoZ)) addAntiCand(ecoX, ecoZ);
            addAntiCand(home[0], home[2]);
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || u.isMobileBuilder) continue;
                if (u.isFactory || u.def == fusionDef || u.def == advancedFusionDef ||
                    u.def == nukeDef || u.def == lrpcDef || u.def == shieldDef)
                    addAntiCand(u.x, u.z);
                if (cands.size() >= 24) break;
            }
            std::sort(cands.begin(), cands.end(),
                      [](const AntiCand& a, const AntiCand& b) {
                          return a.score > b.score;
                      });
            float cl = std::max(140.0f, footprintRadius(antinukeDef) * 1.6f);
            float x = 0, z = 0;
            float bestScore = -1.0f;
            bool found = false;
            for (const AntiCand& c : cands) {
                float tx = 0, tz = 0;
                if (!findBuildSpotAround(c.x, c.z, antinukeDef, cl, tx, tz,
                                         cl, 700.0f, 80.0f, 120.0f))
                    continue;
                if (!found || c.score > bestScore) {
                    found = true; x = tx; z = tz; bestScore = c.score;
                }
                if (bestScore > 0.0f) break;
            }
            if (!found) found = findBuildSpot(antinukeDef, cl, x, z);
            if (!found) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            bool firstAnti = (nAntinuke == 0 && pendAntinuke == 0);
            if (!issueBuild(builder.id, antinukeDef, x, z, false, firstAnti)) return false;
            queueSite(antinukeDef, x, z, frame, -1, 17, builder.id);
            if (frame - lastAntinukeLogFrame >= 300) {
                lastAntinukeLogFrame = frame;
                char anbuf[190];
                std::snprintf(anbuf, sizeof(anbuf),
                              "antinuke placement: anchor=(%.0f,%.0f) score=%.0f radius=%.0f systems=%d",
                              x, z, std::max(0.0f, bestScore), antiR,
                              nAntinuke + pendAntinuke + 1);
                log(anbuf);
            }
            return true;
        };

        auto tryNuke = [&](const UnitInfo& builder) -> bool {
            if (nukeDef < 0 || !canBuilderBuild(builder.def, nukeDef)) return false;
            if (frame < strategicRetryFrame) return false;
            float x = 0, z = 0;
            float cl = std::max(200.0f, footprintRadius(nukeDef) * 1.8f);
            bool found = false;
            for (float c : {cl, cl * 0.8f, cl * 0.65f}) {
                if (findBuildSpot(nukeDef, c, x, z, 220.0f, 3600.0f)) { found = true; break; }
            }
            if (!found) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            bool firstNuke = (nNuke == 0 && pendNuke == 0);
            if (!issueBuild(builder.id, nukeDef, x, z, false, firstNuke)) return false;
            queueSite(nukeDef, x, z, frame, -1, 18, builder.id);
            return true;
        };

        auto tryLRPC = [&](const UnitInfo& builder) -> bool {
            if (lrpcDef < 0 || !canBuilderBuild(builder.def, lrpcDef)) return false;
            if (frame < strategicRetryFrame) return false;
            float x = 0, z = 0;
            float cl = std::max(140.0f, footprintRadius(lrpcDef) * 1.5f);
            // Put long-range artillery on the enemy-facing side of the base.
            float tx = enemyBase[0], tz = enemyBase[2];
            defenseAnchor(tx, tz);
            float dx = tx - home[0], dz = tz - home[2];
            float len = std::sqrt(dx * dx + dz * dz);
            float cx = home[0], cz = home[2];
            if (len > 1.0f) {
                float reach = std::min(650.0f, len * 0.35f);
                cx += dx / len * reach;
                cz += dz / len * reach;
            }
            // Prefer high ground around the enemy-facing side while keeping
            // the gun in base coverage; evaluate several candidate centres.
            bool found = false;
            float bestH = -1e30f, bestScore = -1e30f;
            float bx = 0.0f, bz = 0.0f;
            auto considerCenter = [&](float ccx, float ccz) {
                float tx = 0.0f, tz = 0.0f;
                if (!findBuildSpotAround(ccx, ccz, lrpcDef, cl, tx, tz,
                                         cl, 560.0f, 90.0f, 110.0f))
                    return;
                float h = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, tx, tz) : 0.0f;
                float dEnemy = dist2D(tx, tz, enemyBase[0], enemyBase[2]);
                float sc = h + std::min(80.0f, 7000.0f / std::max(1.0f, dEnemy)) +
                           (dist2D(tx, tz, ccx, ccz) < 120.0f ? 2.0f : 0.0f);
                if (!found || sc > bestScore) {
                    found = true; bestScore = sc; bestH = h;
                    bx = tx; bz = tz;
                }
            };
            considerCenter(cx, cz);
            considerCenter(home[0], home[2]);
            for (int k = 0; k < 8; ++k) {
                float a = float(k) * PI * 0.25f + 0.2f;
                considerCenter(cx + std::cos(a) * 360.0f, cz + std::sin(a) * 360.0f);
            }
            if (found) { x = bx; z = bz; }
            if (!found) found = findBuildSpot(lrpcDef, cl, x, z, 220.0f, 3600.0f);
            if (!found) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            if (frame - lastLrpcFocusFrame >= 300) {
                char lpbuf[150];
                std::snprintf(lpbuf, sizeof(lpbuf),
                              "lrpc placement: at (%.0f,%.0f) elevation=%.0f",
                              x, z, bestH);
                log(lpbuf);
            }
            bool firstLrpc = (nLRPC == 0 && pendLRPC == 0);
            if (!issueBuild(builder.id, lrpcDef, x, z, false, firstLrpc)) return false;
            queueSite(lrpcDef, x, z, frame, -1, 19, builder.id);
            return true;
        };

        auto tryFactory = [&](const UnitInfo& builder) -> bool {
            if (factoryDef < 0 || !canBuilderBuild(builder.def, factoryDef)) return false;
            if (t1LabRetired) return false;
            float x = 0, z = 0;
            bool found = false;
            float facX = home[0], facZ = home[2];
            bool haveFac = factoryClusterAnchor(facX, facZ);
            for (float clearance : {240.0f, 220.0f, 200.0f}) {
                if (haveFac && findBuildSpotAround(facX, facZ, factoryDef, clearance, x, z,
                                                    clearance, 700.0f, 80.0f, 90.0f)) {
                    found = true; break;
                }
                if (findBuildSpot(factoryDef, clearance, x, z)) { found = true; break; }
            }
            if (!found) return false;
            if (!issueBuild(builder.id, factoryDef, x, z, false)) return false;
            queueSite(factoryDef, x, z, frame, -1, 2, builder.id);
            return true;
        };

        auto tryAdvFactory = [&](const UnitInfo& builder) -> bool {
            if (advFactoryDef < 0 || !canBuilderBuild(builder.def, advFactoryDef)) return false;
            if (frame < strategicRetryFrame) return false;
            float x = 0, z = 0;
            bool found = false;
            // Prefer the T2 lab right beside our single T1 land lab so the base
            // nano support/turrets cover it and the layout stays compact.
            const UnitInfo* baseLab = nullptr;
            float bestLabD = 1e30f;
            for (const UnitInfo& u : ownUnits) {
                if (u.isFactory && u.def == factoryDef && !u.beingBuilt) {
                    float d = dist2D(u.x, u.z, builder.x, builder.z);
                    if (d < bestLabD) { bestLabD = d; baseLab = &u; }
                }
            }
            // First try to place the T2 lab within nano-tower build range so
            // existing base build-power towers assist its construction. Try
            // every nearby nano/pending tower, not just the first anchor, so
            // an extra T2 lab does not fall back outside build-tower range
            // when one cluster is crowded.
            float rx = baseLab ? baseLab->x : home[0];
            float rz = baseLab ? baseLab->z : home[2];
            std::vector<std::pair<float, float>> nanoAnchors;
            for (const UnitInfo& u : ownUnits) {
                if ((u.def == nanoDef || u.def == advNanoDef) && !u.beingBuilt)
                    nanoAnchors.push_back({u.x, u.z});
            }
            for (const Pending& p : pending) {
                if (p.kind == 6) nanoAnchors.push_back({p.x, p.z});
            }
            std::sort(nanoAnchors.begin(), nanoAnchors.end(),
                      [&](const std::pair<float, float>& a, const std::pair<float, float>& b) {
                          return dist2D(a.first, a.second, rx, rz) <
                                 dist2D(b.first, b.second, rx, rz);
                      });
            bool firstT2 = (nAdvFactory == 0 && pendAdvFactory == 0);
            // Keep the first T2 lab close to home/nano support so it finishes
            // promptly; later labs (once the base is crowded) may use the
            // wider base area again.
            float nanoMaxR = firstT2 ? 460.0f : 1600.0f;
            float nanoHomeLimit = firstT2 ? 950.0f : 3000.0f;
            float labMaxR = firstT2 ? 560.0f : 1800.0f;
            float labHomeLimit = firstT2 ? 1000.0f : 3000.0f;
            float homeMaxR = firstT2 ? 950.0f : 2600.0f;
            int nanoAnchorsTried = 0;
            for (const auto& na : nanoAnchors) {
                if (found || nanoAnchorsTried++ >= 8) break;
                for (float clearance : {260.0f, 220.0f, 190.0f}) {
                    if (findBuildSpotAround(na.first, na.second, advFactoryDef, clearance,
                                            x, z, clearance, nanoMaxR,
                                            firstT2 ? 70.0f : 110.0f,
                                            firstT2 ? 75.0f : 120.0f) &&
                        dist2D(x, z, home[0], home[2]) <= nanoHomeLimit) {
                        found = true; break;
                    }
                }
            }
            if (!found && baseLab) {
                for (float clearance : {320.0f, 280.0f, 245.0f}) {
                    if (findBuildSpotAround(baseLab->x, baseLab->z, advFactoryDef, clearance,
                                            x, z, clearance, labMaxR) &&
                        dist2D(x, z, home[0], home[2]) <= labHomeLimit) {
                        found = true; break;
                    }
                }
            }
            if (!found) {
                for (float clearance : {320.0f, 280.0f, 245.0f}) {
                    if (findBuildSpotAround(home[0], home[2], advFactoryDef, clearance,
                                            x, z, clearance, homeMaxR)) {
                        found = true; break;
                    }
                }
            }
            if (!found) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            // The first T2 lab is the tech priority and must not be starved
            // by the resource cushion while generators/converters are queued.
            if (!issueBuild(builder.id, advFactoryDef, x, z, false, firstT2)) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            queueSite(advFactoryDef, x, z, frame, -1, 5, builder.id);
            return true;
        };

        auto tryGantry = [&](const UnitInfo& builder) -> bool {
            if (gantDef < 0 || !canBuilderBuild(builder.def, gantDef)) return false;
            if (frame < strategicRetryFrame) return false;
            float x = 0, z = 0;
            bool found = false;
            // Large footprint: search much farther than the old 2400 radius
            // and relax spacing if the base has become crowded; a gantry is a
            // base-scale project, not an in-base ornament.
            for (float clearance : {420.0f, 360.0f, 300.0f}) {
                if (findBuildSpotAround(home[0], home[2], gantDef, clearance, x, z,
                                        clearance, 4200.0f, 140.0f, 200.0f)) {
                    found = true; break;
                }
                if (findBuildSpot(gantDef, clearance, x, z, 220.0f, 4200.0f)) {
                    found = true; break;
                }
            }
            if (!found) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            bool firstGantry = (nGant == 0 && pendGant == 0);
            if (!issueBuild(builder.id, gantDef, x, z, false, firstGantry)) return false;
            queueSite(gantDef, x, z, frame, -1, 8, builder.id);
            return true;
        };

        auto tryAirFactory = [&](const UnitInfo& builder) -> bool {
            if (airFactoryDef < 0 || !canBuilderBuild(builder.def, airFactoryDef)) return false;
            float x = 0, z = 0;
            bool found = false;
            float facX = home[0], facZ = home[2];
            bool haveFac = factoryClusterAnchor(facX, facZ);
            for (float clearance : {250.0f, 220.0f, 200.0f}) {
                if (haveFac && findBuildSpotAround(facX, facZ, airFactoryDef, clearance, x, z,
                                                    clearance, 750.0f, 80.0f, 90.0f)) {
                    found = true; break;
                }
                if (findBuildSpot(airFactoryDef, clearance, x, z)) { found = true; break; }
            }
            if (!found) return false;
            if (!issueBuild(builder.id, airFactoryDef, x, z, false)) return false;
            queueSite(airFactoryDef, x, z, frame, -1, 10, builder.id);
            return true;
        };

        auto tryAdvAirFactory = [&](const UnitInfo& builder) -> bool {
            if (advAirFactoryDef < 0 || !canBuilderBuild(builder.def, advAirFactoryDef)) return false;
            float x = 0, z = 0;
            bool found = false;
            for (float clearance : {320.0f, 280.0f, 240.0f}) {
                if (findBuildSpot(advAirFactoryDef, clearance, x, z)) { found = true; break; }
            }
            if (!found) return false;
            if (!issueBuild(builder.id, advAirFactoryDef, x, z, false)) return false;
            queueSite(advAirFactoryDef, x, z, frame, -1, 11, builder.id);
            return true;
        };

        auto tryNavalFactory = [&](const UnitInfo& builder) -> bool {
            if (navalFactoryDef < 0 || !hasWaterNear || !canBuilderBuild(builder.def, navalFactoryDef))
                return false;
            float x = 0, z = 0;
            bool found = false;
            for (float clearance : {200.0f, 175.0f, 150.0f}) {
                if (findBuildSpotAround(waterPoint[0], waterPoint[1], navalFactoryDef, clearance,
                                        x, z, 30.0f, 1200.0f)) {
                    found = true;
                    break;
                }
            }
            if (!found) return false;
            if (!issueBuild(builder.id, navalFactoryDef, x, z, false)) return false;
            queueSite(navalFactoryDef, x, z, frame, -1, 16, builder.id);
            return true;
        };

        auto tryHoverFactory = [&](const UnitInfo& builder) -> bool {
            if (hoverFactoryDef < 0 || !hasWaterNear || !canBuilderBuild(builder.def, hoverFactoryDef))
                return false;
            float x = 0, z = 0;
            bool found = false;
            for (float clearance : {250.0f, 220.0f, 190.0f}) {
                if (findBuildSpot(hoverFactoryDef, clearance, x, z)) { found = true; break; }
            }
            if (!found) return false;
            if (!issueBuild(builder.id, hoverFactoryDef, x, z, false)) return false;
            queueSite(hoverFactoryDef, x, z, frame, -1, 20, builder.id);
            return true;
        };

        auto countOuterTowers = [&]() -> int {
            int c = 0;
            for (const UnitInfo& d : ownUnits) {
                if (d.beingBuilt) continue;
                bool towerDef = (d.def == defenseDef || d.def == heavyDefenseDef ||
                                 d.def == eliteDefenseDef || d.def == aaDef ||
                                 d.def == heavyAADef || d.def == eliteAADef);
                if (!towerDef) continue;
                if (dist2D(d.x, d.z, home[0], home[2]) > 1200.0f) c++;
            }
            for (const Pending& q : pending) {
                if (q.kind != 3 && q.kind != 7) continue;
                if (dist2D(q.x, q.z, home[0], home[2]) > 1200.0f) c++;
            }
            return c;
        };
        auto baseDefenseTowerCount = [&]() -> int {
            int c = 0;
            for (const UnitInfo& d : ownUnits) {
                if (d.beingBuilt) continue;
                bool groundTower = (d.def == defenseDef ||
                                    d.def == heavyDefenseDef ||
                                    d.def == eliteDefenseDef);
                if (!groundTower) continue;
                if (dist2D(d.x, d.z, home[0], home[2]) <= 1200.0f) c++;
            }
            for (const Pending& q : pending) {
                if (q.kind != 3) continue;
                if (dist2D(q.x, q.z, home[0], home[2]) <= 1200.0f) c++;
            }
            return c;
        };
        auto outerTowerLimit = [&]() -> int {
            int limit = 2;
            int heldMex = nMex + pendMex;
            if (mIncome >= 55.0f && heldMex >= 10) limit++;
            if (mIncome >= 55.0f && heldMex >= 16) limit++;
            if (mIncome >= 110.0f) limit++;
            if (mIncome >= 110.0f && heldMex >= 24) limit++;
            if (mIncome >= 200.0f) limit++;
            if (mIncome >= 340.0f) limit++;
            // Raided extractors buy coverage in proportion to the actual
            // losses: the enemy keeps coming back through the same gaps.
            int recentMexLoss = 0;
            for (const LostStructure& ls : lostStructures) {
                if (frame - ls.frame > 3600) continue;
                auto ld = defs.find(ls.defId);
                if (ld != defs.end() && ld->second.extractsMetal > 0.01f)
                    recentMexLoss++;
            }
            if (recentMexLoss > 0)
                limit += std::min(6, (recentMexLoss + 1) / 2);
            if (enemyThreatPower > 0.0f || inDanger) limit++;
            return std::clamp(limit, 2, 16);
        };
        auto tryDefense = [&](const UnitInfo& builder, bool forceLight = false) -> bool {
            if (defenseDef < 0 || !canBuilderBuild(builder.def, defenseDef)) return false;
            // Mix light laser towers with heavier anti-swarm towers (beamer /
            // heavy laser) after the first two light towers. Scheduled opening
            // steps stay on the light tower until the early line is set.
            int doneDef = nDefense + pendDef;
            int towerDef = defenseDef;
            // Allied fortification: when an observed ally has a defensive
            // cluster toward the enemy, lend one or two guns to its weak point
            // while keeping the total under our defence share budget.
            if (!forceLight && openingComplete && nFactory >= 1 &&
                !allyDefenseClusters.empty() &&
                doneDef < desiredDefense + std::min(2, int(allyDefenseClusters.size()))) {
                float bestAllyD = 1e30f;
                int bestAllyIdx = -1;
                for (int ai = 0; ai < int(allyDefenseClusters.size()); ++ai) {
                    const AllyDefenseCluster& ac = allyDefenseClusters[size_t(ai)];
                    int near = 0;
                    for (const UnitInfo& u : ownUnits) {
                        if (!u.beingBuilt && isCombatDefense(u) &&
                            dist2D(u.x, u.z, ac.x, ac.z) < 850.0f) near++;
                    }
                    if (near >= 2) continue;
                    float dAllyEnemy = dist2D(ac.x, ac.z, enemyBase[0], enemyBase[2]);
                    float dHomeEnemy = dist2D(home[0], home[2], enemyBase[0], enemyBase[2]);
                    float score = dist2D(ac.x, ac.z, home[0], home[2]) +
                                  (dAllyEnemy < dHomeEnemy ? -900.0f : 0.0f);
                    if (score < bestAllyD) { bestAllyD = score; bestAllyIdx = ai; }
                }
                if (bestAllyIdx >= 0) {
                    const AllyDefenseCluster& ac = allyDefenseClusters[size_t(bestAllyIdx)];
                    int useDef = defenseDef;
                    if (heavyDefenseDef >= 0 && doneDef >= 2 &&
                        canBuilderBuild(builder.def, heavyDefenseDef))
                        useDef = heavyDefenseDef;
                    float ax = ac.x, az = ac.z;
                    float ddx = enemyBase[0] - ax, ddz = enemyBase[2] - az;
                    float ddl = std::sqrt(ddx * ddx + ddz * ddz);
                    if (ddl > 1.0f) { ax += ddx / ddl * 180.0f; az += ddz / ddl * 180.0f; }
                    float fx = 0.0f, fz = 0.0f;
                    bool placed = findBuildSpotAround(ax, az, useDef, 90.0f, fx, fz,
                                                      110.0f, 520.0f, 60.0f, 90.0f);
                    if (!placed)
                        placed = findBuildSpotAround(ac.x, ac.z, useDef, 90.0f, fx, fz,
                                                     110.0f, 560.0f, 60.0f, 90.0f);
                    if (placed && issueBuild(builder.id, useDef, fx, fz, false)) {
                        queueSite(useDef, fx, fz, frame, -1, 3, builder.id);
                        if (frame - lastAllyFortifyLogFrame >= 300) {
                            lastAllyFortifyLogFrame = frame;
                            char afbuf[200];
                            std::snprintf(afbuf, sizeof(afbuf),
                                          "ally fortify: %s at (%.0f,%.0f) near ally cluster (%.0f,%.0f) towers=%d",
                                          defName(useDef).c_str(), fx, fz, ac.x, ac.z,
                                          ac.towers);
                            log(afbuf);
                        }
                        return true;
                    }
                }
            }
            if (!forceLight && eliteDefenseDef >= 0 && nAdvFactory >= 1 &&
                effIncome >= 120.0f && doneDef >= 3 &&
                (doneDef % 5 == 4) &&
                canBuilderBuild(builder.def, eliteDefenseDef)) {
                towerDef = eliteDefenseDef;
                if (frame - lastDefenseTierLogFrame >= 600) {
                    lastDefenseTierLogFrame = frame;
                    char dtbuf[190];
                    std::snprintf(dtbuf, sizeof(dtbuf),
                                  "defense tier: elite %s (ground towers=%d income=%.0f)",
                                  defName(eliteDefenseDef).c_str(), doneDef, effIncome);
                    log(dtbuf);
                }
            } else if (!forceLight && heavyDefenseDef >= 0 && doneDef >= 2 &&
                       (doneDef % 3 == 2 || inDanger) &&
                       canBuilderBuild(builder.def, heavyDefenseDef)) {
                towerDef = heavyDefenseDef;
            }
            // Cluster base defenses around the factory and economy anchors
            // first: turrets right beside the lab and power/converters.
            if ((nDefense + pendDef) < 4) {
                float anchorsX[3] = {home[0], home[0], home[0]};
                float anchorsZ[3] = {home[2], home[2], home[2]};
                bool haveFac = factoryClusterAnchor(anchorsX[0], anchorsZ[0]);
                bool haveEco = economyClusterAnchor(anchorsX[1], anchorsZ[1]);
                int tries = 0;
                if (haveFac) { anchorsX[tries] = anchorsX[0]; anchorsZ[tries] = anchorsZ[0]; ++tries; }
                if (haveEco) { anchorsX[tries] = anchorsX[1]; anchorsZ[tries] = anchorsZ[1]; ++tries; }
                if (tries == 1) {
                    anchorsX[1] = home[0]; anchorsZ[1] = home[2]; tries = 2;
                } else if (tries == 0) {
                    anchorsX[0] = home[0]; anchorsZ[0] = home[2]; tries = 1;
                }
                // Alternate factory/economy anchors by current tower count.
                int startIdx = (nDefense + nAA) % tries;
                for (int k = 0; k < tries; ++k) {
                    int ai = (startIdx + k) % tries;
                    float x = 0, z = 0;
                    bool spotOk = findLatticeSpotAround(towerDef, anchorsX[ai], anchorsZ[ai],
                                                        95.0f, x, z, 540.0f, 96.0f);
                    if (!spotOk) {
                        spotOk = findBuildSpotAround(anchorsX[ai], anchorsZ[ai], towerDef, 95.0f,
                                                     x, z, 120.0f, 560.0f, 60.0f, 90.0f);
                    }
                    if (spotOk) {
                        if (!issueBuild(builder.id, towerDef, x, z, false)) return false;
                        queueSite(towerDef, x, z, frame, -1, 3, builder.id);
                        return true;
                    }
                }
            }
            // Dedicated outer-extractor coverage: build a defensive tower
            // beside each far extractor that lacks one. Builders reachable to
            // it are preferred, and the nearest uncovered outer extractor is
            // filled first so expansion sites get local protection. Skip it
            // while the home core itself is under direct attack so base wall
            // coverage wins over remote towers.
            bool baseDirectThreat = false;
            for (const EnemyInfo& e : enemies) {
                if (dist2D(e.x, e.z, home[0], home[2]) < 1400.0f) {
                    baseDirectThreat = true;
                    break;
                }
            }
            int outerTowerCount = forceLight ? 0 : countOuterTowers();
            int maxOuterTowers = outerTowerLimit();
            int baseTowersNow = baseDefenseTowerCount();
            int baseWallFloor = std::min(desiredDefense, 6);
            if (!forceLight && !baseDirectThreat && !inDanger &&
                baseTowersNow >= baseWallFloor &&
                (openingComplete || frame >= 5 * 60 * 30) &&
                outerTowerCount < maxOuterTowers) {
                // Outer extractor cover uses the cheap standard tower on a
                // limited number of remote mexes (not one per extractor on
                // large maps, which would consume the whole construction
                // budget); elite / heavy mix-ins stay in the base defense line.
                int outerTowerDef = defenseDef;
                if (outerTowerDef < 0 || !canBuilderBuild(builder.def, outerTowerDef))
                    outerTowerDef = towerDef;
                if (outerTowerDef >= 0 && canBuilderBuild(builder.def, outerTowerDef)) {
                    float outerRange = 320.0f;
                    if (auto odit = defs.find(outerTowerDef);
                        odit != defs.end() && odit->second.weaponRange > 80.0f)
                        outerRange = std::clamp(odit->second.weaponRange * 0.80f,
                                                200.0f, 620.0f);
                    float coverRadius = std::max(180.0f, outerRange);
                    const UnitInfo* outerTarget = nullptr;
                    float bestOuterScore = 1e30f;
                    for (const UnitInfo& u : ownUnits) {
                        if (!u.isExtractor || u.beingBuilt) continue;
                        if (dist2D(u.x, u.z, home[0], home[2]) <= 1200.0f) continue;
                        bool covered = false;
                        for (const UnitInfo& d : ownUnits) {
                            if (d.beingBuilt || !isCombatDefense(d)) continue;
                            if (dist2D(d.x, d.z, u.x, u.z) <= coverRadius) {
                                covered = true; break;
                            }
                        }
                        if (!covered) {
                            for (const Pending& q : pending) {
                                if ((q.kind == 3 || q.kind == 7) &&
                                    dist2D(q.x, q.z, u.x, u.z) <= coverRadius) {
                                    covered = true; break;
                                }
                            }
                        }
                        if (covered) continue;
                        float d = dist2D(builder.x, builder.z, u.x, u.z);
                        if (threatAt(u.x, u.z) > 400.0f) d -= 220.0f;
                        float arr = enemyArrivalTimeAt(u.x, u.z);
                        if (arr < 45.0f) d -= (45.0f - arr) * 18.0f;
                        for (const LostStructure& ls : lostStructures) {
                            if (frame - ls.frame > 1800) continue;
                            if (ls.defId != u.def) continue;
                            if (dist2D(ls.x, ls.z, u.x, u.z) < 180.0f) {
                                d -= 500.0f;
                                break;
                            }
                        }
                        if (d < bestOuterScore) {
                            bestOuterScore = d; outerTarget = &u;
                        }
                    }
                    if (outerTarget) {
                        float ox = 0.0f, oz = 0.0f;
                        bool placed = findBuildSpotAround(
                            outerTarget->x, outerTarget->z, outerTowerDef,
                            90.0f, ox, oz, 110.0f, coverRadius, 55.0f, 90.0f);
                        if (placed && issueBuild(builder.id, outerTowerDef, ox, oz, false)) {
                            queueSite(outerTowerDef, ox, oz, frame, -1, 3, builder.id);
                            if (frame - lastOuterTowerLogFrame >= 300) {
                                lastOuterTowerLogFrame = frame;
                                char otbuf[200];
                                std::snprintf(otbuf, sizeof(otbuf),
                                              "outer tower: %s at (%.0f,%.0f) covers extractor (%.0f,%.0f)",
                                              defName(outerTowerDef).c_str(), ox, oz,
                                              outerTarget->x, outerTarget->z);
                                log(otbuf);
                            }
                            return true;
                        }
                    }
                }
            }
            // Coverage-driven wall: place the next gun where the most valuable
            // currently-uncovered base ground / outer extractor is, staying
            // within weapon reach of the thing it protects instead of pushing
            // isolated towers far forward toward the enemy base.
            float coverR = 360.0f;
            if (auto tdit = defs.find(towerDef); tdit != defs.end() &&
                tdit->second.weaponRange > 80.0f)
                coverR = std::clamp(tdit->second.weaponRange * 0.85f, 300.0f, 700.0f);
            auto coveredNear = [&](float ax, float az, float r) {
                int c = 0;
                ownUnitGrid.query(ax, az, r, gridScratch);
                for (int idx : gridScratch) {
                    if (idx < 0 || idx >= int(ownUnits.size())) continue;
                    const UnitInfo& d = ownUnits[idx];
                    if (!isCombatDefense(d)) continue;
                    if (dist2D(d.x, d.z, ax, az) < r) c++;
                }
                for (const Pending& q : pending) {
                    if ((q.kind == 3 || q.kind == 7) &&
                        dist2D(q.x, q.z, ax, az) < r) c++;
                }
                return c;
            };
            struct DefAnchor { float x, z, value; bool lane; };
            // Terrain choke probe: fewer buildable ring cells around a point
            // indicate a narrower approach, which deserves extra anchor weight.
            auto chokeBonus = [&](float cx, float cz) -> float {
                if (!cb->Map_isPossibleToBuildAt || towerDef < 0) return 0.0f;
                float cy = cb->Map_getElevationAt
                               ? cb->Map_getElevationAt(aiId, cx, cz) : home[1];
                float pp[3] = {cx, cy, cz};
                int buildable = 0;
                for (int k = 0; k < 16; ++k) {
                    float a = 2.0f * PI * float(k) / 16.0f;
                    pp[0] = cx + std::cos(a) * 180.0f;
                    pp[2] = cz + std::sin(a) * 180.0f;
                    if (cb->Map_isPossibleToBuildAt(aiId, towerDef, pp, 0)) buildable++;
                }
                if (buildable >= 3 && buildable <= 9)
                    return float(10 - buildable) * 28.0f;
                return 0.0f;
            };
            std::vector<DefAnchor> defAnchors;
            auto addDefAnchor = [&](float ax, float az, float bonus, bool lane = false) {
                for (const DefAnchor& a : defAnchors) {
                    if (dist2D(a.x, a.z, ax, az) < coverR * 0.45f) return;
                }
                float prot = protectedValueNear(ax, az, coverR);
                int cov = coveredNear(ax, az, coverR * 0.8f);
                float origin = attackOriginBonus(ax, az, coverR * 1.25f);
                float arr = enemyArrivalTimeAt(ax, az);
                float arrBonus = (arr < 45.0f) ? (45.0f - arr) * 16.0f : 0.0f;
                float val = Market::defenseGapValue(prot, threatAt(ax, az), cov) +
                            bonus + origin * 180.0f + arrBonus;
                defAnchors.push_back({ax, az, val, lane});
            };
            float facX = home[0], facZ = home[2];
            if (factoryClusterAnchor(facX, facZ)) addDefAnchor(facX, facZ, 120.0f);
            float ecoX = home[0], ecoZ = home[2];
            if (economyClusterAnchor(ecoX, ecoZ)) addDefAnchor(ecoX, ecoZ, 80.0f);
            addDefAnchor(home[0], home[2], 60.0f);
            // Fortify observed allied defence clusters and the frontmost ally
            // position: gaps near allied guns are shared team weak points.
            for (const AllyDefenseCluster& ac : allyDefenseClusters) {
                float bonus = 170.0f + std::min(140.0f, float(ac.towers) * 26.0f);
                if (ac.aa == 0 && enemyAir > 0) bonus += 70.0f;
                addDefAnchor(ac.x, ac.z, bonus, true);
                float adx = enemyBase[0] - ac.x, adz = enemyBase[2] - ac.z;
                float alen = std::sqrt(adx * adx + adz * adz);
                if (alen > 1.0f)
                    addDefAnchor(ac.x + adx / alen * 190.0f,
                                 ac.z + adz / alen * 190.0f, bonus * 0.8f, true);
            }
            // Layered approach lane: when a visible force or recent attack
            // origin points at the base, seed forward anchors along that lane
            // plus two shoulder positions so turrets form a wall facing the
            // approach instead of scattering around the rear.
            float laneVX = 0.0f, laneVZ = 0.0f, laneWeight = 0.0f;
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly || e.isEconomy || e.isConstructor || e.isExtractor)
                    continue;
                float d = dist2D(home[0], home[2], e.x, e.z);
                if (d < 150.0f || d > 6500.0f) continue;
                float w = std::min(1800.0f, std::max(20.0f, e.power));
                laneVX += (e.x - home[0]) / d * w;
                laneVZ += (e.z - home[2]) / d * w;
                laneWeight += w;
            }
            for (const AttackOrigin& o : attackOrigins) {
                if (frame - o.frame > 3600) continue;
                float d = dist2D(home[0], home[2], o.x, o.z);
                if (d < 150.0f || d > 6500.0f) continue;
                float rec = 1.0f - std::clamp(float(frame - o.frame) / 3600.0f, 0.0f, 1.0f);
                float w = 220.0f * rec * o.weight;
                laneVX += (o.x - home[0]) / d * w;
                laneVZ += (o.z - home[2]) / d * w;
                laneWeight += w;
            }
            float laneLen = std::sqrt(laneVX * laneVX + laneVZ * laneVZ);
            if (laneLen > 0.01f) {
                float dirX = laneVX / laneLen, dirZ = laneVZ / laneLen;
                float standoff = std::clamp(coverR * 0.85f, 360.0f, 620.0f);
                float lx = clampMapX(home[0] + dirX * standoff, 180.0f);
                float lz = clampMapZ(home[2] + dirZ * standoff, 180.0f);
                float laneBonus = 220.0f + std::min(260.0f, laneWeight * 0.12f) +
                                  chokeBonus(lx, lz);
                addDefAnchor(lx, lz, laneBonus, true);
                float px = -dirZ, pz = dirX;
                addDefAnchor(lx + px * 260.0f, lz + pz * 260.0f, laneBonus * 0.65f, true);
                addDefAnchor(lx - px * 260.0f, lz - pz * 260.0f, laneBonus * 0.65f, true);
                if (frame - lastDefenseLaneLogFrame >= 900) {
                    lastDefenseLaneLogFrame = frame;
                    char lanebuf[190];
                    std::snprintf(lanebuf, sizeof(lanebuf),
                                  "defense lane: anchor=(%.0f,%.0f) dir=(%.2f,%.2f) weight=%.0f standoff=%.0f",
                                  lx, lz, dirX, dirZ, laneWeight, standoff);
                    log(lanebuf);
                }
            }
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || u.isMobileBuilder || u.isDefense) continue;
                bool important = u.isFactory || u.isExtractor || u.isEnergy ||
                                 u.def == converterDef || u.def == advConverterDef ||
                                 u.def == fusionDef || u.def == advancedFusionDef ||
                                 u.def == advEnergyDef || u.def == nukeDef ||
                                 u.def == lrpcDef || u.def == antinukeDef ||
                                 u.def == shieldDef;
                if (!important) continue;
                bool farExtractor = u.isExtractor &&
                    dist2D(u.x, u.z, home[0], home[2]) > 1200.0f;
                if (farExtractor && outerTowerCount >= maxOuterTowers) continue;
                float bonus = farExtractor ? 350.0f : 0.0f;
                addDefAnchor(u.x, u.z, bonus);
                if (defAnchors.size() >= 36) break;
            }
            // Refill positions where a tower, extractor or other useful
            // building was recently destroyed; the threat pulse from the loss
            // and the recency bonus make the hole competitive with fresh
            // development anchors.
            for (const LostStructure& ls : lostStructures) {
                if (frame - ls.frame > 3600) continue;
                auto ld = defs.find(ls.defId);
                if (ld == defs.end()) continue;
                const DefInfo& ldInfo = ld->second;
                bool wasDefense = ldInfo.canAttack && ldInfo.speed <= 1.0f;
                bool wasEco = ldInfo.extractsMetal > 0.01f ||
                              ldInfo.energyMake > 0.01f ||
                              ldInfo.energyUpkeep < -0.01f ||
                              ldInfo.windGen > 0.01f ||
                              ldInfo.radarRadius > 0.01f ||
                              ldInfo.costMetal >= 200.0f;
                if (!wasDefense && !wasEco) continue;
                float rec = 1.0f - std::clamp(float(frame - ls.frame) / 3600.0f, 0.0f, 1.0f);
                addDefAnchor(ls.x, ls.z, 140.0f + rec * (wasDefense ? 280.0f : 180.0f));
                if (defAnchors.size() >= 44) break;
            }
            for (const AttackOrigin& o : attackOrigins) {
                if (frame - o.frame > 3600) continue;
                float rec = 1.0f - std::clamp(float(frame - o.frame) / 3600.0f, 0.0f, 1.0f);
                addDefAnchor(o.x, o.z, 120.0f + rec * 200.0f * o.weight +
                                               chokeBonus(o.x, o.z) * 0.5f);
                if (defAnchors.size() >= 52) break;
            }
            std::sort(defAnchors.begin(), defAnchors.end(),
                      [](const DefAnchor& a, const DefAnchor& b) {
                return a.value > b.value;
            });
            float maxSearchR = std::clamp(coverR * 0.70f, 260.0f, 520.0f);
            int anchorsTried = 0;
            for (const DefAnchor& a : defAnchors) {
                if (anchorsTried++ >= 6) break;
                if (coveredNear(a.x, a.z, coverR * 0.8f) >= 2) continue;
                int useDef = towerDef;
                if (a.lane && eliteDefenseDef >= 0 && nAdvFactory >= 1 &&
                    effIncome >= 120.0f && doneDef >= 1 &&
                    canBuilderBuild(builder.def, eliteDefenseDef))
                    useDef = eliteDefenseDef;
                else if (a.lane && heavyDefenseDef >= 0 && doneDef >= 1 &&
                         canBuilderBuild(builder.def, heavyDefenseDef))
                    useDef = heavyDefenseDef;
                float x = 0, z = 0;
                if (!findBuildSpotAround(a.x, a.z, useDef, 90.0f, x, z,
                                         100.0f, maxSearchR, 70.0f, 90.0f))
                    continue;
                if (!issueBuild(builder.id, useDef, x, z, false)) return false;
                queueSite(useDef, x, z, frame, -1, 3, builder.id);
                return true;
            }
            float x = 0, z = 0;
            if (!findBuildSpotAround(home[0], home[2], towerDef, 90.0f, x, z,
                                     150.0f, 900.0f, 80.0f, 100.0f)) {
                if (!findBuildSpot(towerDef, 90.0f, x, z, 220.0f, 1800.0f))
                    return false;
            }
            if (!issueBuild(builder.id, towerDef, x, z, false)) return false;
            queueSite(towerDef, x, z, frame, -1, 3, builder.id);
            return true;
        };

        auto tryAA = [&](const UnitInfo& builder) -> bool {
            if (aaDef < 0 || !canBuilderBuild(builder.def, aaDef)) return false;
            int doneAA = nAA + pendAA;
            int towerDef = aaDef;
            if (eliteAADef >= 0 && nAdvFactory >= 1 && effIncome >= 150.0f &&
                doneAA >= 4 && (doneAA % 4 == 3 || enemyAir >= 3) &&
                canBuilderBuild(builder.def, eliteAADef)) {
                towerDef = eliteAADef;
                if (frame - lastDefenseTierLogFrame >= 600) {
                    lastDefenseTierLogFrame = frame;
                    char dtabuf[190];
                    std::snprintf(dtabuf, sizeof(dtabuf),
                                  "defense tier: elite AA %s (AA towers=%d enemyAir=%d)",
                                  defName(eliteAADef).c_str(), doneAA, enemyAir);
                    log(dtabuf);
                }
            } else if (heavyAADef >= 0 && doneAA >= 2 &&
                       (doneAA % 3 == 2 || (enemyAir > 0 && (doneAA % 2) == 1)) &&
                       canBuilderBuild(builder.def, heavyAADef)) {
                towerDef = heavyAADef;
            }
            float coverR = 520.0f;
            if (auto tdit = defs.find(towerDef); tdit != defs.end() &&
                tdit->second.weaponRange > 100.0f)
                coverR = std::clamp(tdit->second.weaponRange * 0.9f, 300.0f, 700.0f);
            auto aaNear = [&](float ax, float az, float r) {
                int c = 0;
                for (const UnitInfo& u : ownUnits)
                    if ((u.def == aaDef || u.def == heavyAADef ||
                         u.def == eliteAADef) &&
                        dist2D(u.x, u.z, ax, az) < r) c++;
                for (const Pending& q : pending)
                    if (q.kind == 7 && dist2D(q.x, q.z, ax, az) < r) c++;
                return c;
            };
            struct AAAnchor { float x; float z; int want; float value; int covered; };
            std::vector<AAAnchor> anchors;
            float facX = home[0], facZ = home[2];
            float ecoX = home[0], ecoZ = home[2];
            bool haveFac = factoryClusterAnchor(facX, facZ);
            bool haveEco = economyClusterAnchor(ecoX, ecoZ);
            auto wantForValue = [&](float ax, float az, float value) -> int {
                int want = 2 + std::min(2, nProduction / 4);
                if (value >= 3000.0f) want += 1;
                if (value >= 6000.0f) want += 1;
                if (threatAt(ax, az) >= 1800.0f) want += 1;
                return std::min(5, want);
            };
            if (haveFac) {
                float fv = protectedValueNear(facX, facZ, 620.0f);
                anchors.push_back({facX, facZ, wantForValue(facX, facZ, fv), fv, 0});
            }
            if (haveEco) {
                float ev = protectedValueNear(ecoX, ecoZ, 620.0f);
                anchors.push_back({ecoX, ecoZ, wantForValue(ecoX, ecoZ, ev), ev, 0});
            }
            for (const LostStructure& ls : lostStructures) {
                if (frame - ls.frame > 3600) continue;
                auto ld = defs.find(ls.defId);
                if (ld == defs.end()) continue;
                const DefInfo& ldInfo = ld->second;
                bool worthCovering = ldInfo.extractsMetal > 0.01f ||
                                     ldInfo.energyMake > 0.01f ||
                                     ldInfo.energyUpkeep < -0.01f ||
                                     (ldInfo.canAttack && ldInfo.speed <= 1.0f) ||
                                     ldInfo.costMetal >= 300.0f;
                if (!worthCovering) continue;
                float rec = 1.0f - std::clamp(float(frame - ls.frame) / 3600.0f, 0.0f, 1.0f);
                anchors.push_back({ls.x, ls.z, 2,
                                   protectedValueNear(ls.x, ls.z, 520.0f) + 220.0f * rec, 0});
                if (anchors.size() >= 48) break;
            }
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || u.isMobileBuilder) continue;
                bool important = u.isFactory || u.isExtractor ||
                                 u.def == fusionDef || u.def == advEnergyDef ||
                                 u.def == converterDef || u.def == advConverterDef ||
                                 u.def == nukeDef || u.def == lrpcDef ||
                                 u.def == antinukeDef;
                if (!important) continue;
                if (u.isExtractor && dist2D(u.x, u.z, home[0], home[2]) <= 1200.0f)
                    continue;
                anchors.push_back({u.x, u.z, 1, protectedValueNear(u.x, u.z, 420.0f), 0});
            }
            for (const AllyDefenseCluster& ac : allyDefenseClusters) {
                if (ac.aa > 0) continue;
                float av = 260.0f + float(ac.towers) * 85.0f;
                anchors.push_back({ac.x, ac.z, wantForValue(ac.x, ac.z, av),
                                   av, 0});
            }
            if (anchors.empty())
                anchors.push_back({home[0], home[2], 2,
                                   protectedValueNear(home[0], home[2], 620.0f), 0});
            for (AAAnchor& a : anchors)
                a.covered = aaNear(a.x, a.z, coverR * 0.8f);
            std::sort(anchors.begin(), anchors.end(), [&](const AAAnchor& a, const AAAnchor& b) {
                int da = a.want - a.covered;
                int db = b.want - b.covered;
                if (da != db) return da > db;
                return a.value > b.value;
            });
            // Cover the clusters that actually lack AA protection first:
            // factory/economy blocks, strategic buildings and outer extractors.
            int aaAnchorsTried = 0;
            for (const AAAnchor& a : anchors) {
                if (aaAnchorsTried++ >= 6) break;
                if (a.covered >= a.want) continue;
                float x = 0, z = 0;
                bool ok = findLatticeSpotAround(towerDef, a.x, a.z, 85.0f, x, z,
                                                500.0f, 96.0f);
                if (!ok)
                    ok = findBuildSpotAround(a.x, a.z, towerDef, 85.0f, x, z,
                                             105.0f, 480.0f, 55.0f, 80.0f);
                if (!ok) continue;
                if (aaNear(x, z, 96.0f) > 0) continue;
                if (!issueBuild(builder.id, towerDef, x, z, false)) return false;
                queueSite(towerDef, x, z, frame, -1, 7, builder.id);
                return true;
            }
            // All anchors satisfied: extra AA covers the base approach / nearest
            // enemy aircraft instead of stacking on one cluster.
            float tx = enemyBase[0], tz = enemyBase[2];
            defenseAnchor(tx, tz);
            float bestD = 1e30f;
            for (const EnemyInfo& e : enemies) {
                if (!e.isAir) continue;
                float d = dist2D(e.x, e.z, home[0], home[2]);
                if (d < bestD) { bestD = d; tx = e.x; tz = e.z; }
            }
            float dx = tx - home[0], dz = tz - home[2];
            float len = std::sqrt(dx * dx + dz * dz);
            float cx = home[0], cz = home[2];
            if (len > 1.0f) {
                float reach = std::min(1200.0f, len * 0.45f);
                cx += dx / len * reach;
                cz += dz / len * reach;
            }
            for (float startR : {130.0f, 220.0f, 320.0f}) {
                float x = 0, z = 0;
                if (!findBuildSpotAround(cx, cz, towerDef, 85.0f, x, z,
                                         startR, 1200.0f))
                    continue;
                if (aaNear(x, z, 110.0f) > 0) continue;
                if (!issueBuild(builder.id, towerDef, x, z, false)) return false;
                queueSite(towerDef, x, z, frame, -1, 7, builder.id);
                return true;
            }
            float x = 0, z = 0;
            if (!findBuildSpot(towerDef, 85.0f, x, z, 220.0f, 2600.0f)) return false;
            if (!issueBuild(builder.id, towerDef, x, z, false)) return false;
            queueSite(towerDef, x, z, frame, -1, 7, builder.id);
            return true;
        };

        auto tryNano = [&](const UnitInfo& builder, int forcedDef = -1) -> bool {
            int towerDef = forcedDef >= 0 ? forcedDef : nanoDef;
            if (forcedDef < 0 && advNanoDef >= 0 && nAdvFactory >= 1 && mIncome >= 35.0f &&
                (nAdvNano + pendAdvNano) < desiredAdvNano &&
                canBuilderBuild(builder.def, advNanoDef)) {
                towerDef = advNanoDef;
            }
            if (towerDef < 0 || !canBuilderBuild(builder.def, towerDef)) return false;
            float nanoSide = 32.0f;
            if (auto ndit = defs.find(towerDef); ndit != defs.end())
                nanoSide = float(std::max(ndit->second.xsize, ndit->second.zsize)) * 8.0f;
            float towerClear = std::max(16.0f, nanoSide);
            float nanoPitch = std::ceil(towerClear / 16.0f) * 16.0f;
            auto addNano = [&](float x, float z) -> bool {
                if (!issueBuild(builder.id, towerDef, x, z, false)) return false;
                queueSite(towerDef, x, z, frame, -1, 6, builder.id);
                return true;
            };
            float coverR = 390.0f;
            if (auto tdit = defs.find(towerDef); tdit != defs.end() && tdit->second.buildDistance > 1.0f)
                coverR = std::min(420.0f, tdit->second.buildDistance * 0.95f);

            // First cover any factory lacking its caretakers in build range.
            if (auto ndit = defs.find(towerDef); ndit != defs.end()) {
                float reach = coverR;
                for (const UnitInfo& f : ownUnits) {
                    if (!f.isFactory || f.isMobileBuilder) continue;
                    int need = 2;
                    if (f.def == advFactoryDef || f.def == gantDef) need = (f.def == gantDef) ? 9 : 4;
                    else if (f.def == airFactoryDef || f.def == advAirFactoryDef) need = 4;
                    else if (f.def == navalFactoryDef || f.def == hoverFactoryDef) need = 2;
                    int have = 0;
                    for (const UnitInfo& v : ownUnits) {
                        if ((v.def == nanoDef || v.def == advNanoDef) && !v.beingBuilt &&
                            dist2D(v.x, v.z, f.x, f.z) <= reach) have++;
                    }
                    for (const Pending& q : pending)
                        if (q.kind == 6 && dist2D(q.x, q.z, f.x, f.z) <= reach) have++;
                    if (have >= need) continue;
                    float nx = 0, nz = 0;
                    bool placedNano = findLatticeSpotAround(towerDef, f.x, f.z, towerClear,
                                                            nx, nz, 370.0f, nanoPitch);
                    if (!placedNano)
                        placedNano = findBuildSpotAround(f.x, f.z, towerDef, towerClear,
                                                         nx, nz, std::max(48.0f, towerClear + 16.0f),
                                                         370.0f, 48.0f, 72.0f);
                    if (placedNano && addNano(nx, nz)) return true;
                }
            }

            // Build-power towers should sit in the middle of the base so their
            // build range covers both the factory and the resource/economy
            // buildings. Compute the weighted centroid of factories, power,
            // converters and nearby extractors, then score candidate spots by
            // how much key infrastructure they cover. Existing nano clusters
            // still pull up to four towers per cluster for mutual assistance.
            float coreX = home[0], coreZ = home[2], coreW = 0.0f;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || u.isMobileBuilder) continue;
                if (u.def == nanoDef || u.def == advNanoDef) continue;
                bool fac = u.isFactory;
                bool econ = u.isEnergy || u.isExtractor ||
                            (converterDef >= 0 && u.def == converterDef) ||
                            (advConverterDef >= 0 && u.def == advConverterDef) ||
                            (advEnergyDef >= 0 && u.def == advEnergyDef) ||
                            (fusionDef >= 0 && u.def == fusionDef);
                if (!fac && !econ) continue;
                if (dist2D(u.x, u.z, home[0], home[2]) > 1800.0f) continue;
                float w = fac ? 4.0f : 1.5f;
                coreX += u.x * w; coreZ += u.z * w; coreW += w;
            }
            if (coreW > 0.0f) { coreX /= coreW; coreZ /= coreW; }

            struct Anchor { float x; float z; int priority; };
            std::vector<Anchor> anchors;
            anchors.push_back({coreX, coreZ, 0});
            // Existing unfinished/complete towers as cluster anchors.
            for (const UnitInfo& u : ownUnits) {
                if ((u.def != nanoDef && u.def != advNanoDef) || u.beingBuilt) continue;
                int nb = 0;
                for (const UnitInfo& v : ownUnits)
                    if ((v.def == nanoDef || v.def == advNanoDef) && !v.beingBuilt &&
                        v.id != u.id && dist2D(v.x, v.z, u.x, u.z) < 280.0f) nb++;
                for (const Pending& q : pending)
                    if (q.kind == 6 && dist2D(q.x, q.z, u.x, u.z) < 280.0f) nb++;
                if (nb < 4) anchors.push_back({u.x, u.z, 1});
            }
            for (const Pending& q : pending) {
                if (q.kind != 6) continue;
                int nb = 0;
                for (const Pending& r : pending)
                    if (r.kind == 6 && dist2D(r.x, r.z, q.x, q.z) < 280.0f) nb++;
                if (nb < 4) anchors.push_back({q.x, q.z, 1});
            }
            // Key buildings: factories first, then power/converters/energy.
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || u.isMobileBuilder) continue;
                if (u.def == nanoDef || u.def == advNanoDef) continue;
                int pr = 4;
                if ((nukeDef >= 0 && u.def == nukeDef) ||
                    (antinukeDef >= 0 && u.def == antinukeDef) ||
                    (gantDef >= 0 && u.def == gantDef) ||
                    (lrpcDef >= 0 && u.def == lrpcDef)) pr = 2;
                else if (u.isFactory) pr = 2;
                else if ((fusionDef >= 0 && u.def == fusionDef) ||
                         (advancedFusionDef >= 0 && u.def == advancedFusionDef) ||
                         (advEnergyDef >= 0 && u.def == advEnergyDef) ||
                         (converterDef >= 0 && u.def == converterDef) ||
                         (advConverterDef >= 0 && u.def == advConverterDef) ||
                         u.isEnergy) pr = 3;
                else if (u.isExtractor) pr = 4;
                anchors.push_back({u.x, u.z, pr});
            }
            for (const Pending& q : pending) {
                int pr = 4;
                if (q.kind == 17 || q.kind == 18 || q.kind == 8 || q.kind == 19) pr = 2;
                else if (q.kind == 2 || q.kind == 5) pr = 2;
                else if (q.kind == 1 || q.kind == 13 || q.kind == 14) pr = 3;
                else if (q.kind != 6 && q.kind != 3 && q.kind != 7) continue;
                anchors.push_back({q.x, q.z, pr});
            }
            const size_t keepN = std::min<size_t>(anchors.size(), 12);
            std::partial_sort(anchors.begin(), anchors.begin() + keepN, anchors.end(),
                              [&](const Anchor& a, const Anchor& b) {
                if (a.priority != b.priority) return a.priority < b.priority;
                return dist2D(a.x, a.z, coreX, coreZ) <
                       dist2D(b.x, b.z, coreX, coreZ);
            });

            auto scoreSpot = [&](float x, float z) -> float {
                float score = 0.0f;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt || u.isMobileBuilder || u.def == nanoDef || u.def == advNanoDef) continue;
                    float d = dist2D(x, z, u.x, u.z);
                    if (d > coverR) continue;
                    if (u.isFactory) score += 12.0f;
                    else if (u.isExtractor) score += 1.5f;
                    else if ((converterDef >= 0 && u.def == converterDef) ||
                             (advConverterDef >= 0 && u.def == advConverterDef) ||
                             (advEnergyDef >= 0 && u.def == advEnergyDef) ||
                             (fusionDef >= 0 && u.def == fusionDef) ||
                             (nukeDef >= 0 && u.def == nukeDef) ||
                             (antinukeDef >= 0 && u.def == antinukeDef) ||
                             (gantDef >= 0 && u.def == gantDef) ||
                             (lrpcDef >= 0 && u.def == lrpcDef)) score += 4.0f;
                    else if (u.isEnergy) score += 2.0f;
                }
                for (const Pending& q : pending) {
                    if (q.kind == 6) continue;
                    if (dist2D(x, z, q.x, q.z) > coverR) continue;
                    if (q.kind == 2 || q.kind == 5 || q.kind == 8 || q.kind == 13 ||
                        q.kind == 17 || q.kind == 18 || q.kind == 19) score += 6.0f;
                    else if (q.kind == 1 || q.kind == 14 || q.kind == 0) score += 2.0f;
                }
                int nb = 0;
                for (const UnitInfo& u : ownUnits)
                    if ((u.def == nanoDef || u.def == advNanoDef) && !u.beingBuilt &&
                        dist2D(x, z, u.x, u.z) < 280.0f) nb++;
                for (const Pending& q : pending)
                    if (q.kind == 6 && dist2D(x, z, q.x, q.z) < 280.0f) nb++;
                if (nb >= 1 && nb < 4) score += 5.0f;
                else if (nb >= 4) score -= 7.0f;
                score -= dist2D(x, z, coreX, coreZ) * 0.004f;
                return score;
            };

            float bestX = 0.0f, bestZ = 0.0f, bestScore = -1e30f;
            bool found = false;
            int considered = 0;
            for (const Anchor& a : anchors) {
                if (considered++ >= 12) break;
                float firstR = std::max(48.0f, towerClear + 16.0f);
                float x = 0.0f, z = 0.0f;
                if (!findBuildSpotAround(a.x, a.z, towerDef, towerClear, x, z,
                                         firstR, 390.0f))
                    continue;
                float sc = scoreSpot(x, z);
                if (!found || sc > bestScore) {
                    found = true; bestScore = sc; bestX = x; bestZ = z;
                }
            }
            if (found) return addNano(bestX, bestZ);
            // Last resort: spread extra build-power towers around the base.
            {
                float x = 0, z = 0;
                if (findBuildSpotAround(home[0], home[2], towerDef, towerClear, x, z,
                                        180.0f, 1700.0f)) {
                    return addNano(x, z);
                }
            }
            return false;
        };

        auto tryRadar = [&](const UnitInfo& builder) -> bool {
            if (radarDef < 0 || !canBuilderBuild(builder.def, radarDef)) return false;
            int radarTowerDef = radarDef;
            if (advRadarDef >= 0 && (nRadar + pendRadar) >= 1 && mIncome >= 50.0f &&
                canBuilderBuild(builder.def, advRadarDef))
                radarTowerDef = advRadarDef;
            // Additional radars ONLY cover far outer extractors; if none are
            // uncovered, do not stack another radar next to the base radar.
            if (nRadar >= 1) {
                bool placedOuter = false;
                const UnitInfo* outer = nullptr;
                float bestD = 1e30f;
                for (const UnitInfo& u : ownUnits) {
                    if (!u.isExtractor || u.beingBuilt) continue;
                    if (dist2D(u.x, u.z, home[0], home[2]) <= 1200.0f) continue;
                    bool covered = false;
                    for (const UnitInfo& r : ownUnits) {
                        if ((r.def == radarDef || r.def == advRadarDef) && dist2D(r.x, r.z, u.x, u.z) < 1400.0f) {
                            covered = true; break;
                        }
                    }
                    if (covered) continue;
                    float d = dist2D(builder.x, builder.z, u.x, u.z);
                    if (d < bestD) { bestD = d; outer = &u; }
                }
                if (outer) {
                    float x = 0, z = 0;
                    if (findBuildSpotAround(outer->x, outer->z, radarTowerDef, 100.0f, x, z, 120.0f, 700.0f) &&
                        !radarSiteCovered(x, z)) {
                        if (issueBuild(builder.id, radarTowerDef, x, z, false)) {
                            queueSite(radarTowerDef, x, z, frame, -1, 4, builder.id);
                            placedOuter = true;
                            return true;
                        }
                    }
                }
                if (!placedOuter) return false;
            }
            float x = 0, z = 0;
            float facX = home[0], facZ = home[2];
            bool haveFac = factoryClusterAnchor(facX, facZ);
            bool foundRadar = haveFac &&
                              findLatticeSpotAround(radarTowerDef, facX, facZ, 100.0f, x, z,
                                                    560.0f, 112.0f);
            if (!foundRadar && haveFac) {
                foundRadar = findBuildSpotAround(facX, facZ, radarTowerDef, 100.0f, x, z,
                                                 120.0f, 560.0f, 60.0f, 90.0f);
            }
            if (!foundRadar && !findBuildSpot(radarTowerDef, 100.0f, x, z, 140.0f, 1200.0f))
                return false;
            if (!issueBuild(builder.id, radarTowerDef, x, z, false)) return false;
            queueSite(radarTowerDef, x, z, frame, -1, 4, builder.id);
            return true;
        };

        auto tryShield = [&](const UnitInfo& builder) -> bool {
            if (shieldDef < 0 || !canBuilderBuild(builder.def, shieldDef)) return false;
            if (frame < strategicRetryFrame) return false;
            float shieldR = 350.0f;
            if (auto sdit = defs.find(shieldDef); sdit != defs.end() &&
                sdit->second.shieldRadius > 1.0f)
                shieldR = sdit->second.shieldRadius;
            // Score candidate shield anchors by uncovered important-building
            // value inside the actual discovered shield radius. Already-covered
            // buildings do not pull extra shields, so later shields spread to
            // the economy block or the threat-facing approach instead of
            // stacking on the factory.
            auto uncoveredValue = [&](float cx, float cz) -> float {
                float total = 0.0f;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt || u.def == shieldDef) continue;
                    auto udit = defs.find(u.def);
                    if (udit == defs.end() || udit->second.speed > 1.0f) continue;
                    if (dist2D(u.x, u.z, cx, cz) > shieldR * 0.92f) continue;
                    bool covered = false;
                    for (const UnitInfo& v : ownUnits) {
                        if (v.beingBuilt || v.def != shieldDef) continue;
                        if (dist2D(v.x, v.z, u.x, u.z) <= shieldR * 0.92f) {
                            covered = true; break;
                        }
                    }
                    if (!covered) {
                        for (const Pending& q : pending) {
                            if (q.kind == 21 && q.defId == shieldDef &&
                                dist2D(q.x, q.z, u.x, u.z) <= shieldR * 0.92f) {
                                covered = true; break;
                            }
                        }
                    }
                    if (covered) continue;
                    float w = std::max(40.0f, udit->second.costMetal);
                    if (u.isFactory || u.isExtractor) w *= 1.35f;
                    if (u.def == nukeDef || u.def == lrpcDef ||
                        u.def == antinukeDef || u.def == fusionDef ||
                        u.def == advancedFusionDef)
                        w *= 1.25f;
                    total += w;
                }
                return total;
            };
            struct ShieldCand { float x, z, score; };
            std::vector<ShieldCand> c1;
            auto addShieldCand = [&](float cx, float cz) {
                cx = clampMapX(cx, 180.0f);
                cz = clampMapZ(cz, 180.0f);
                for (const ShieldCand& e : c1) {
                    if (dist2D(e.x, e.z, cx, cz) < 140.0f) return;
                }
                c1.push_back({cx, cz, uncoveredValue(cx, cz)});
            };
            float facX = home[0], facZ = home[2];
            float ecoX = home[0], ecoZ = home[2];
            bool haveFac = factoryClusterAnchor(facX, facZ);
            bool haveEco = economyClusterAnchor(ecoX, ecoZ);
            if (haveFac) addShieldCand(facX, facZ);
            if (haveEco) addShieldCand(ecoX, ecoZ);
            addShieldCand(home[0], home[2]);
            // Threat/approach-facing candidate between the base and the
            // weighted visible enemy vector / recent attack origins.
            float vx = 0.0f, vz = 0.0f, vw = 0.0f;
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly || e.isEconomy || e.isConstructor || e.isExtractor)
                    continue;
                float d = dist2D(home[0], home[2], e.x, e.z);
                if (d < 150.0f || d > 6500.0f) continue;
                float w = std::min(1800.0f, std::max(20.0f, e.power));
                if (e.role == UnitRole::Artillery || e.role == UnitRole::Heavy)
                    w *= 1.4f;
                vx += (e.x - home[0]) / d * w;
                vz += (e.z - home[2]) / d * w;
                vw += w;
            }
            for (const AttackOrigin& o : attackOrigins) {
                if (frame - o.frame > 3600) continue;
                float d = dist2D(home[0], home[2], o.x, o.z);
                if (d < 150.0f || d > 6500.0f) continue;
                float rec = 1.0f - std::clamp(float(frame - o.frame) / 3600.0f, 0.0f, 1.0f);
                float w = 250.0f * rec * o.weight;
                vx += (o.x - home[0]) / d * w;
                vz += (o.z - home[2]) / d * w;
                vw += w;
            }
            float vl = std::sqrt(vx * vx + vz * vz);
            if (vl > 0.01f) {
                float dx = vx / vl, dz = vz / vl;
                float bx = haveFac ? facX : home[0];
                float bz = haveFac ? facZ : home[2];
                addShieldCand(bx + dx * shieldR * 0.55f,
                              bz + dz * shieldR * 0.55f);
            }
            std::sort(c1.begin(), c1.end(), [](const ShieldCand& a, const ShieldCand& b) {
                return a.score > b.score;
            });
            float x = 0, z = 0;
            float bestScore = -1.0f;
            bool found = false;
            for (const ShieldCand& c : c1) {
                float tx = 0, tz = 0;
                bool ok = findBuildSpotAround(c.x, c.z, shieldDef, 120.0f, tx, tz,
                                              130.0f, 650.0f, 60.0f, 90.0f);
                if (!ok) continue;
                if (!found || c.score > bestScore) {
                    found = true; x = tx; z = tz; bestScore = c.score;
                }
                if (found && bestScore > 0.0f) break;
            }
            if (!found)
                found = findBuildSpot(shieldDef, 120.0f, x, z, 160.0f, 2400.0f);
            if (!found) {
                strategicRetryFrame = frame + 90;
                return false;
            }
            bool firstShield = (nShield == 0 && nShieldPending == 0);
            if (!issueBuild(builder.id, shieldDef, x, z, false, firstShield)) return false;
            queueSite(shieldDef, x, z, frame, -1, 21, builder.id);
            if (frame - lastShieldLogFrame >= 300) {
                lastShieldLogFrame = frame;
                char shbuf[190];
                std::snprintf(shbuf, sizeof(shbuf),
                              "shield placement: anchor=(%.0f,%.0f) score=%.0f radius=%.0f shields=%d",
                              x, z, std::max(0.0f, bestScore), shieldR,
                              nShield + nShieldPending + 1);
                log(shbuf);
            }
            return true;
        };

        auto tryCoastalDefense = [&](const UnitInfo& builder, bool* outAA = nullptr) -> bool {
            if (!hasWaterNear || nNavalFactory < 1) return false;
            if (defenseDef < 0 && aaDef < 0) return false;
            auto coastalTowerCount = [&](int limitRadius) -> int {
                int c = 0;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt) continue;
                    if (u.def != defenseDef && u.def != heavyDefenseDef &&
                        u.def != eliteDefenseDef && u.def != aaDef &&
                        u.def != heavyAADef && u.def != eliteAADef)
                        continue;
                    if (dist2D(u.x, u.z, waterPoint[0], waterPoint[1]) <= limitRadius) c++;
                }
                for (const Pending& q : pending) {
                    if ((q.kind == 3 || q.kind == 7) &&
                        dist2D(q.x, q.z, waterPoint[0], waterPoint[1]) <= limitRadius) c++;
                }
                return c;
            };
            bool airPressure = (enemyAir > 0 || enemyAirNear > 0);
            int towerDef = defenseDef;
            const char* kind = "ground";
            if (airPressure && aaDef >= 0) {
                // Prefer a coastal AA tower when enemy air is active and the
                // shipyard area has no AA coverage yet.
                bool haveCoastalAA = false;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt) continue;
                    if ((u.def == aaDef || u.def == heavyAADef || u.def == eliteAADef) &&
                        dist2D(u.x, u.z, waterPoint[0], waterPoint[1]) <= 900.0f) {
                        haveCoastalAA = true; break;
                    }
                }
                for (const Pending& q : pending) {
                    if (q.kind == 7 && dist2D(q.x, q.z, waterPoint[0], waterPoint[1]) <= 900.0f)
                        haveCoastalAA = true;
                }
                if (!haveCoastalAA) {
                    towerDef = aaDef;
                    if (heavyAADef >= 0 && nAdvFactory >= 1 && effIncome >= 120.0f &&
                        canBuilderBuild(builder.def, heavyAADef))
                        towerDef = heavyAADef;
                    if (eliteAADef >= 0 && nAdvFactory >= 1 && effIncome >= 180.0f &&
                        enemyAir >= 3 && canBuilderBuild(builder.def, eliteAADef))
                        towerDef = eliteAADef;
                    if (!canBuilderBuild(builder.def, towerDef)) towerDef = aaDef;
                    kind = "aa";
                    if (!canBuilderBuild(builder.def, towerDef) || towerDef < 0) {
                        towerDef = defenseDef;
                        kind = "ground";
                    }
                }
            }
            if (towerDef < 0 || !canBuilderBuild(builder.def, towerDef)) {
                towerDef = defenseDef;
                kind = "ground";
            }
            if (towerDef < 0 || !canBuilderBuild(builder.def, towerDef)) return false;
            if (kind[0] == 'g' && nAdvFactory >= 1 && effIncome >= 120.0f) {
                if (eliteDefenseDef >= 0 && (inDanger || enemyTurtle) &&
                    canBuilderBuild(builder.def, eliteDefenseDef))
                    towerDef = eliteDefenseDef;
                else if (heavyDefenseDef >= 0 && coastalTowerCount(900) >= 1 &&
                         canBuilderBuild(builder.def, heavyDefenseDef))
                    towerDef = heavyDefenseDef;
            }
            float x = 0, z = 0;
            if (!findBuildSpotAround(waterPoint[0], waterPoint[1], towerDef, 95.0f,
                                     x, z, 140.0f, 950.0f, 60.0f, 90.0f))
                return false;
            if (!issueBuild(builder.id, towerDef, x, z, false)) return false;
            if (outAA) *outAA = (kind[0] == 'a');
            queueSite(towerDef, x, z, frame, -1, kind[0] == 'a' ? 7 : 3, builder.id);
            if (frame - lastCoastalLogFrame >= 300) {
                lastCoastalLogFrame = frame;
                char cdbuf[190];
                std::snprintf(cdbuf, sizeof(cdbuf),
                              "coastal defense: %s(%s) at (%.0f,%.0f) water=(%.0f,%.0f)",
                              defName(towerDef).c_str(), kind, x, z,
                              waterPoint[0], waterPoint[1]);
                log(cdbuf);
            }
            return true;
        };

        auto tryConverter = [&](const UnitInfo& builder, bool forceBasic = false) -> bool {
            if (converterDef < 0 && advConverterDef < 0) return false;
            int useDef = converterDef;
            if (!forceBasic) {
                // After the T2 power switch, only build advanced converters on
                // normal jobs; never keep adding cheap T1 makers on a cramped
                // map. Scheduled opening steps can still request basic ones.
                if (t2ConvSwitch) {
                    if (!canBuilderBuild(builder.def, advConverterDef)) return false;
                    useDef = advConverterDef;
                } else if (advConverterDef >= 0 && converterDef >= 0 &&
                           nConverter >= 3 && (nConverter % 4) == 3 &&
                           mIncome >= 24.0f && canBuilderBuild(builder.def, advConverterDef)) {
                    useDef = advConverterDef;
                }
            }
            if (!canBuilderBuild(builder.def, useDef)) {
                if (useDef != converterDef && converterDef >= 0 &&
                    canBuilderBuild(builder.def, converterDef))
                    useDef = converterDef;
                else return false;
            }
            float x = 0, z = 0;
            float ecoX = home[0], ecoZ = home[2];
            bool haveEco = economyClusterAnchor(ecoX, ecoZ);
            float side = 32.0f;
            if (auto cdit = defs.find(useDef); cdit != defs.end())
                side = float(std::max(cdit->second.xsize, cdit->second.zsize)) * 8.0f;
            float tight = std::max(16.0f, side);
            float convPitch = std::ceil(tight / 16.0f) * 16.0f;
            bool found = haveEco &&
                         findLatticeSpotAround(useDef, ecoX, ecoZ, tight, x, z,
                                               520.0f, convPitch);
            if (!found && haveEco) {
                found = findBuildSpotAround(ecoX, ecoZ, useDef, tight, x, z,
                                            tight, 520.0f, 32.0f, 48.0f);
            }
            if (!found) {
                found = findLatticeSpotAround(useDef, home[0], home[2], tight, x, z,
                                              900.0f, convPitch);
            }
            if (!found) {
                found = findBuildSpotAround(home[0], home[2], useDef, tight, x, z,
                                            tight, 900.0f, 40.0f, 60.0f);
            }
            if (!found) return false;
            if (!issueBuild(builder.id, useDef, x, z, false)) return false;
            queueSite(useDef, x, z, frame, -1, 14, builder.id);
            return true;
        };

        auto tryJammer = [&](const UnitInfo& builder) -> bool {
            if (jammerDef < 0 || !canBuilderBuild(builder.def, jammerDef)) return false;
            float x = 0, z = 0;
            if (nJammer > 0) {
                float tx = enemyBase[0], tz = enemyBase[2];
                defenseAnchor(tx, tz);
                float dx = tx - home[0], dz = tz - home[2];
                float len = std::sqrt(dx * dx + dz * dz);
                float cx = home[0], cz = home[2];
                if (len > 1.0f) {
                    float reach = std::min(420.0f, len * 0.4f);
                    cx += dx / len * reach; cz += dz / len * reach;
                }
                if (findBuildSpotAround(cx, cz, jammerDef, 100.0f, x, z, 130.0f, 900.0f)) {
                    if (issueBuild(builder.id, jammerDef, x, z, false)) {
                        queueSite(jammerDef, x, z, frame, -1, 15, builder.id);
                        return true;
                    }
                }
            }
            if (!findBuildSpot(jammerDef, 100.0f, x, z, 220.0f, 1500.0f)) return false;
            if (!issueBuild(builder.id, jammerDef, x, z, false)) return false;
            queueSite(jammerDef, x, z, frame, -1, 15, builder.id);
            return true;
        };

        // Economy-first opening build plan. Extractors are front-loaded so a
        // large map's metal spots are secured in parallel instead of waiting
        // behind a long line of base turrets; only a compact early wall (4
        // ground towers + 2 AA) is scheduled before T2, while nano towers and
        // power arrive early enough to keep construction spending a full bank.
        // Each step is a target count; extra M targets auto-complete on small
        // maps once every available metal spot is claimed.
        struct OpenStep { char kind; int target; };
        static const OpenStep kOpenPlan[] = {
            // Startup: 2 mex, solar/wind, 3rd mex + energy, then lab, two
            // construction turrets and energy storage, then base growth.
            {'M', 1}, {'M', 2}, {'P', 1}, {'M', 3}, {'P', 2}, {'F', 1},
            {'N', 1}, {'N', 2}, {'S', 1}, {'P', 3},
            {'M', 4}, {'D', 1}, {'C', 1}, {'M', 5}, {'P', 4},
            {'M', 6}, {'R', 1}, {'M', 7}, {'M', 8}
        };
        auto openStepAvailable = [&](char k) -> bool {
            switch (k) {
                case 'F': return factoryDef >= 0;
                case 'M': return mexDef >= 0;
                case 'P': return !t2PowerSwitch &&
                                 (solarDef >= 0 || windDef >= 0 || energyDef >= 0);
                case 'D': return defenseDef >= 0;
                case 'C': return !t2PowerSwitch && converterDef >= 0;
                case 'A': return !latePowerPhase && advEnergyDef >= 0;
                case 'Q': return aaDef >= 0;
                case 'R': return radarDef >= 0;
                case 'N': return nanoDef >= 0;
                case 'S': return energyStorageDef >= 0 && !t2PowerSwitch;
                default: return false;
            }
        };
        auto openStepCount = [&](char k) -> int {
            switch (k) {
                case 'F': return nFactory + pendFactory;
                case 'M': return nMex + pendMex;
                case 'P': return nEnergy + pendEnergy;
                case 'D': return nDefense + pendDef;
                case 'C': return nConverter + pendConverter;
                case 'A': return nAdvEnergy + pendAdvEnergy;
                case 'Q': return nAA + pendAA;
                case 'R': return nRadar + pendRadar;
                case 'N': return nNano + pendNano;
                case 'S': {
                    int c = 0;
                    for (const UnitInfo& u : ownUnits)
                        if (u.def == energyStorageDef) c++;
                    for (const Pending& q : pending)
                        if (q.defId == energyStorageDef) c++;
                    return c;
                }
                default: return 0;
            }
        };
        int totalMetalSpots = int(metalSpotsByHome.size());
        float planConvCap = 70.0f;
        if (converterDef >= 0) {
            auto cit = defs.find(converterDef);
            if (cit != defs.end() && cit->second.converterCapacity > 1.0f)
                planConvCap = cit->second.converterCapacity;
        }
        // Only schedule as many converters as the current energy surplus can
        // feed. As later scheduled power comes online the ceiling rises and
        // the plan comes back to fill the next converter step.
        int usefulPlanConverters = int(std::ceil(
            std::max(0.0f, eIncome - eUsage) / std::max(1.0f, planConvCap)));
        auto openStepSatisfied = [&](const OpenStep& s) -> bool {
            if (!openStepAvailable(s.kind)) return true;
            int count = openStepCount(s.kind);
            if (s.kind == 'M' && totalMetalSpots > 0)
                count = std::max(count, std::min(nMex + pendMex, totalMetalSpots));
            if (s.kind == 'M' && totalMetalSpots > 0 &&
                nMex + pendMex >= totalMetalSpots)
                return true;
            if (s.kind == 'C' && count >= usefulPlanConverters) return true;
            return count >= s.target;
        };
        bool recentLoss = false;
        for (auto it = lostStructures.rbegin(); it != lostStructures.rend(); ++it) {
            if (frame - it->frame <= 600) { recentLoss = true; break; }
            if (frame - it->frame > 600) break;
        }
        float enemyGroupNearPower = 0.0f;
        for (const EnemyInfo& e : enemies) {
            if (e.isAir || e.isConstructor || e.isEconomy || e.isExtractor) continue;
            if (dist2D(e.x, e.z, home[0], home[2]) < 3500.0f)
                enemyGroupNearPower += std::max(0.0f, e.power);
        }
        bool baseEmergency = inDanger || enemyAirNear > 0 || recentLoss ||
                             enemyGroupNearPower >= 500.0f;
        bool openingPlanComplete = true;
        int openingFirstUnmet = -1;
        for (int pi = 0; pi < int(sizeof(kOpenPlan) / sizeof(kOpenPlan[0])); ++pi) {
            if (openingPlanSkipped.count(pi) || openingPlanDone.count(pi)) continue;
            if (openStepSatisfied(kOpenPlan[pi])) {
                openingPlanDone.insert(pi);
                continue;
            }
            openingPlanComplete = false;
            openingFirstUnmet = pi;
            break;
        }
        // If the first unmet step makes no count progress for 30 s (blocked
        // spot, missing placement, unreachable extractor), skip just that step
        // so the rest of the sequence and the T2 gate are not held hostage.
        if (openingFirstUnmet >= 0) {
            int currentCount = openStepCount(kOpenPlan[openingFirstUnmet].kind);
            if (openingStallIndex != openingFirstUnmet ||
                openingStallCount != currentCount) {
                openingStallIndex = openingFirstUnmet;
                openingStallCount = currentCount;
                openingStallFrame = frame;
            } else if (baseEmergency) {
                // Under attack builders may be pulled to defence/repair; do
                // not mistake that temporary pause for an unreachable step.
                openingStallFrame = frame;
            } else if (frame - openingStallFrame >= 300) {
                int stalledIdx = openingFirstUnmet;
                openingPlanSkipped.insert(stalledIdx);
                // If an extractor target is unreachable (fewer usable spots),
                // all later extractor targets are unreachable too. Likewise a
                // blocked power generator skips the remaining generator steps
                // so the lab and factory production still come online.
                if (kOpenPlan[stalledIdx].kind == 'M' ||
                    kOpenPlan[stalledIdx].kind == 'P') {
                    char stalledKind = kOpenPlan[stalledIdx].kind;
                    for (int pi = 0; pi < int(sizeof(kOpenPlan) / sizeof(kOpenPlan[0])); ++pi) {
                        if (kOpenPlan[pi].kind != stalledKind) continue;
                        if (stalledKind == 'M' &&
                            kOpenPlan[pi].target <= kOpenPlan[stalledIdx].target)
                            continue;
                        openingPlanSkipped.insert(pi);
                    }
                }
                openingStallIndex = -1;
                openingStallFrame = frame;
                openingPlanComplete = true;
                openingFirstUnmet = -1;
                for (int pi = 0; pi < int(sizeof(kOpenPlan) / sizeof(kOpenPlan[0])); ++pi) {
                    if (openingPlanSkipped.count(pi) || openingPlanDone.count(pi)) continue;
                    if (openStepSatisfied(kOpenPlan[pi])) {
                        openingPlanDone.insert(pi);
                        continue;
                    }
                    openingPlanComplete = false;
                    openingFirstUnmet = pi;
                    break;
                }
            }
        }
        // Release the direct priority scheduler quickly if a restricted map
        // blocks a scheduled opening step.
        bool openingDone = openingPlanComplete || frame >= 3 * 60 * 30;
        openingComplete = openingDone || (nNano + pendNano) >= 1;
        if (openingDone && !openingPlanLoggedDone) {
            openingPlanLoggedDone = true;
            char obuf[128];
            std::snprintf(obuf, sizeof(obuf),
                          "opening build sequence complete at %.1fs (frame=%d)",
                          float(frame) / 30.0f, frame);
            log(obuf);
        }
        ensureWorkerRoles();

        auto tryHelpUnfinished = [&](const UnitInfo& builder) -> bool {
            for (const ActiveBuildingSite& site : activeBuildSites) {
                auto dit = defs.find(site.defId);
                if (dit == defs.end() || dit->second.costMetal < 80.0f) continue;
                if (!canBuilderBuild(builder.def, site.defId)) continue;
                int unfinishedId = -1;
                float r = structureMatchRadius(site.defId) * 2.0f;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt && u.def == site.defId &&
                        dist2D(u.x, u.z, site.x, site.z) <= r) {
                        unfinishedId = u.id; break;
                    }
                }
                bool neutralSite = neutralNanoframeNear(
                    site.defId, site.x, site.z,
                    std::max(structureMatchRadius(site.defId), 48.0f), false);
                if (unfinishedId < 0 && !neutralSite) continue;
                int workers = 0;
                for (const Pending& p : pending) {
                    if (p.defId == site.defId &&
                        dist2D(p.x, p.z, site.x, site.z) <= 140.0f) workers++;
                }
                if (cb->Unit_CurrentCommand_getId && cb->Unit_CurrentCommand_getParams) {
                    for (const UnitInfo& o : ownUnits) {
                        if (o.id == builder.id || !o.isMobileBuilder || o.beingBuilt ||
                            o.stunned || o.commands <= 0) continue;
                        int cid = cb->Unit_CurrentCommand_getId(aiId, o.id, 0);
                        if (cid != -site.defId) continue;
                        float pp[8] = {0, 0, 0, 0, 0, 0, 0, 0};
                        int np = cb->Unit_CurrentCommand_getParams(aiId, o.id, 0, pp, 8);
                        if (np >= 3 &&
                            dist2D(pp[0], pp[2], site.x, site.z) <= r + 80.0f)
                            workers++;
                    }
                }
                const DefInfo& sd = dit->second;
                float buildSec = (sd.buildTime > 1.0f && sd.buildSpeed > 0.5f)
                                     ? sd.buildTime / sd.buildSpeed : 20.0f;
                float prog = 0.0f;
                if (cb->Unit_getBuildProgress && unfinishedId >= 0)
                    prog = std::clamp(cb->Unit_getBuildProgress(aiId, unfinishedId), 0.0f, 1.0f);
                float remainingSec = std::max(2.0f, buildSec * (1.0f - prog));
                int maxWorkers = std::clamp(
                    1 + int(sd.costMetal / 1000.0f) +
                        int(remainingSec / 35.0f), 1, 4);
                if (workers >= maxWorkers) {
                    sitesPeeledCount++;
                    continue;
                }
                float helperDist = dist2D(builder.x, builder.z, site.x, site.z);
                float builderSpeed = defs.find(builder.def) != defs.end()
                                         ? defs[builder.def].speed : 10.0f;
                float travelSec = helperDist / std::max(1.0f, builderSpeed);
                // A helper is only worth the trip when it arrives while a
                // meaningful amount of work remains.
                if (travelSec > remainingSec * 0.8f + 4.0f) continue;
                if (!issueBuild(builder.id, site.defId, site.x, site.z, false, true)) continue;
                bool adopted = false;
                for (Pending& p : pending) {
                    if (p.defId == site.defId &&
                        dist2D(p.x, p.z, site.x, site.z) <= 120.0f) {
                        p.builderId = builder.id;
                        p.frame = frame;
                        adopted = true;
                        sitesAdoptedCount++;
                        break;
                    }
                }
                if (!adopted)
                    queueSite(site.defId, site.x, site.z, frame, -1, 30, builder.id);
                if (crewJoinLogCount < 48) {
                    crewJoinLogCount++;
                    char cbuf[190];
                    std::snprintf(cbuf, sizeof(cbuf),
                                  "crew join: %s -> %s at (%.0f,%.0f) workers=%d/%d",
                                  defName(builder.def).c_str(),
                                  defName(site.defId).c_str(),
                                  site.x, site.z, workers + 1, maxWorkers);
                    log(cbuf);
                }
                return true;
            }
            return false;
        };

        std::vector<int> usedFeatures;
        std::vector<int> usedRepairs;
        auto tryFieldReclaimNearby = [&](const UnitInfo& b) -> bool {
            if (!openingDone || dist2D(b.x, b.z, home[0], home[2]) <= 1200.0f ||
                !cb->getFeaturesIn || !cb->Feature_getDef || !cb->Feature_getPosition)
                return false;
            std::vector<int> nearbyFeatures;
            gatherFeaturesCached(b.x, b.z, 700.0f, nearbyFeatures);
            int nf = std::min(32, int(nearbyFeatures.size()));
            bool nearReclaim = false;
            for (int i = 0; i < nf; ++i) {
                int fid = nearbyFeatures[size_t(i)];
                if (featureOrderCooling(fid)) continue;
                const FeatureMetaCacheEntry& fm = featureMeta(fid);
                if (fm.defId < 0) continue;
                if (cb->Feature_getReclaimLeft && fm.reclaimLeft <= 0.05f)
                    continue;
                if (cb->FeatureDef_isReclaimable && !fm.reclaimable)
                    continue;
                if (cb->FeatureDef_getContainedResource && metalId >= 0 &&
                    fm.metal <= 0.01f && fm.energy <= 0.01f)
                    continue;
                nearReclaim = true;
                break;
            }
            return nearReclaim && tryReclaim(b, energyLow, usedFeatures);
        };
        // Work slicing: evaluate a bounded batch of idle builders per tick and
        // rotate the cursor so large constructor swarms do not bunch all job
        // scoring into one frame.
        std::vector<int> builderBatch;
        int jobPicked[17] = {0};
        int jobPickedTotal = 0;
        const size_t idleN = idle.size();
        const size_t kMaxBuildersPerTick = size_t(std::max(1, builderBatchLimit));
        const size_t batchLimit = std::min(kMaxBuildersPerTick, idleN);
        size_t batchStart = 0;
        if (idleN > 0) {
            size_t start = size_t(builderSliceCursor) % idleN;
            bool rotateBatch = (idleN > batchLimit) || (start != 0);
            if (!rotateBatch) {
                builderBatch = idle;
            } else {
                batchStart = start;
                for (size_t k = 0; k < batchLimit; ++k)
                    builderBatch.push_back(idle[(start + k) % idleN]);
                if (idleN > batchLimit)
                    builderSliceCursor = static_cast<unsigned int>(
                        (start + batchLimit) % idleN);
                else
                    builderSliceCursor = 0;
            }
        }
        int maxRoutineDirect = std::max(1, (int(builderBatch.size()) * 2) / 3);
        int routineDirectUsed = 0;
        if (!mexAssistHelperIds.empty()) {
            std::unordered_set<int> activeUpgradeBuilders;
            for (const Pending& p : pending)
                if (p.kind == 12 && p.builderId >= 0)
                    activeUpgradeBuilders.insert(p.builderId);
            for (auto hit = mexAssistHelperIds.begin();
                 hit != mexAssistHelperIds.end();) {
                int hid = *hit;
                int guard = currentGuardTarget(hid);
                bool alive = false;
                for (const UnitInfo& ou : ownUnits)
                    if (ou.id == hid) { alive = true; break; }
                if (!alive) { hit = mexAssistHelperIds.erase(hit); continue; }
                if (guard < 0 || !activeUpgradeBuilders.count(guard)) {
                    issueStop(hid);
                    hit = mexAssistHelperIds.erase(hit);
                } else ++hit;
            }
        }
        size_t batchProcessed = 0;
        for (int idx : builderBatch) {
            if (batchProcessed > 0 && tickTimerActive &&
                tickElapsedMs() > CPU_BUILDER_STOP_MS) {
                if (idleN > 0)
                    builderSliceCursor = static_cast<unsigned int>(
                        (batchStart + batchProcessed) % idleN);
                noteCpuGuard("builder batch deferred");
                break;
            }
            batchProcessed++;
            const UnitInfo& b = ownUnits[idx];
            activeBuilderId = b.id;
            bool assigned = false;
            int chosenJobId = -1;

            // Resurrection bots look for wreckage first; if nothing is
            // resurrectable they fall through and act as ordinary builders.
            if (resurrectDef >= 0 && b.def == resurrectDef) {
                assigned = tryResurrect(b, usedFeatures);
                if (!assigned)
                    assigned = tryReclaim(b, energyLow, usedFeatures);
            }

            // First T2 lab has priority once its gate unlocks, even while the
            // opening plan is still finishing its last eco/wall steps.
            if (!assigned && desiredAdvFactories > 0 &&
                (nAdvFactory + pendAdvFactory) < desiredAdvFactories) {
                assigned = tryAdvFactory(b);
                if (assigned) {
                    pendAdvFactory++;
                    if (nAdvFactory == 0 && !t2OrderLogged) {
                        t2OrderLogged = true;
                        char tbuf[128];
                        std::snprintf(tbuf, sizeof(tbuf), "t2 plan: lab ordered at %.1fs (frame=%d)",
                                      float(frame) / 30.0f, frame);
                        log(tbuf);
                    }
                }
            }
            // Help the T2 site with nearby builders while it is pending, even
            // if the opening plan still has eco steps left.
            if (!assigned && (openingDone || pendAdvFactory > 0) &&
                tryHelpUnfinished(b)) {
                assigned = true;
            }
            // Replacements already standing make old basic converters/power
            // safe to clear even if the opening sequence is still running.
            if (!assigned && (openingDone || t2PowerSwitch || nAdvConverter >= 1 ||
                              pendAdvFactory > 0 || nAdvFactory >= 1) &&
                tryReclaimObsolete(b)) {
                assigned = true;
                decisions.hit(DecisionCounters::RECLAIM);
            }

            // A far builder next to reclaimable field wreckage clears it
            // before optional upgrades/buildings/market work.
            if (!assigned && tryFieldReclaimNearby(b)) assigned = true;
            // Commander / T1 constructors assist the T2 constructor while it
            // is upgrading an extractor so each Moho finishes rapidly.
            if (!assigned && advMexDef >= 0 && !canBuilderBuild(b.def, advMexDef)) {
                const Pending* bestUp = nullptr;
                const UnitInfo* bestUpCtor = nullptr;
                float bestUpScore = 1e30f;
                for (const Pending& up : pending) {
                    if (up.kind != 12 || up.builderId < 0) continue;
                    const UnitInfo* ctor = nullptr;
                    for (const UnitInfo& ou : ownUnits)
                        if (ou.id == up.builderId && !ou.beingBuilt) { ctor = &ou; break; }
                    if (!ctor) continue;
                    int helpers = 0;
                    for (const UnitInfo& ov : ownUnits) {
                        if (ov.id == ctor->id) continue;
                        if (!mexAssistHelperIds.count(ov.id)) continue;
                        if (currentGuardTarget(ov.id) == ctor->id) helpers++;
                    }
                    if (helpers >= 2) continue;
                    if (!isCommanderUnit(b.id) &&
                        dist2D(b.x, b.z, ctor->x, ctor->z) > 3200.0f)
                        continue;
                    float sc = dist2D(b.x, b.z, ctor->x, ctor->z);
                    if (sc < bestUpScore) {
                        bestUpScore = sc; bestUp = &up; bestUpCtor = ctor;
                    }
                }
                if (bestUp && bestUpCtor && issueGuard(b.id, bestUpCtor->id)) {
                    mexAssistHelperIds.insert(b.id);
                    assigned = true;
                    if (frame - lastMexAssistLogFrame >= 300) {
                        lastMexAssistLogFrame = frame;
                        char mabuf[190];
                        std::snprintf(mabuf, sizeof(mabuf),
                                      "mex assist: %s#%d guards %s#%d upgrading (%.0f,%.0f)",
                                      defName(b.def).c_str(), b.id,
                                      defName(bestUpCtor->def).c_str(), bestUpCtor->id,
                                      bestUp->x, bestUp->z);
                        log(mabuf);
                    }
                }
            }
            // During the opening, T2 constructors upgrade standing extractors
            // before being pulled into routine T1 construction.
            if (!assigned && !openingDone && nAdvFactory >= 1 && advMexDef >= 0 &&
                canBuilderBuild(b.def, advMexDef)) {
                assigned = tryMexUpgrade(b);
            }
            if (!assigned && nFactory >= 1 &&
                (nFactory + pendFactory) < desiredFactories) {
                assigned = tryFactory(b);
                if (assigned) pendFactory++;
            }
            if (!assigned && nAdvFactory >= 1 && airFactoryDef >= 0 &&
                (nAirFactory + pendAirFactory) < desiredAirFactory &&
                (openingDone || !isCommanderUnit(b.id))) {
                assigned = tryAirFactory(b);
                if (assigned) pendAirFactory++;
            }

            if (!assigned && !openingDone) {
                bool isCom = isCommanderDef(b.def);
                bool energyStalled = (nFactory == 0 && (frame - lastEnergyFailFrame) < 900);
                int nBasicPower = nEnergy + pendEnergy;
                auto runOpenStep = [&](char kind) -> bool {
                    bool ok = false;
                    switch (kind) {
                        case 'F':
                            ok = tryFactory(b);
                            if (ok) pendFactory++;
                            break;
                        case 'M':
                            ok = tryMex(b);
                            if (ok) pendMex++;
                            break;
                        case 'P': {
                            int first = (preferWind && windDef >= 0) ? windDef
                                        : (solarDef >= 0 ? solarDef : energyDef);
                            int second = (first == solarDef) ? windDef : solarDef;
                            ok = tryEnergy(b, first, true);
                            if (!ok && second >= 0 && second != first)
                                ok = tryEnergy(b, second, true);
                            if (ok) pendEnergy++;
                            break;
                        }
                        case 'D':
                            ok = tryDefense(b, true);
                            if (ok) pendDef++;
                            break;
                        case 'C':
                            ok = tryConverter(b, true);
                            if (ok) pendConverter++;
                            break;
                        case 'A':
                            ok = tryAdvEnergy(b);
                            if (ok) pendAdvEnergy++;
                            break;
                        case 'R':
                            ok = tryRadar(b);
                            if (ok) pendRadar++;
                            break;
                        case 'Q':
                            ok = tryAA(b);
                            if (ok) pendAA++;
                            break;
                        case 'N':
                            ok = tryNano(b, nanoDef);
                            if (ok) pendNano++;
                            break;
                        case 'S':
                            ok = tryStorage(b, energyStorageDef, 25);
                            break;
                        default: break;
                    }
                    return ok;
                };
                // Emergency preemption: when enemies are at the base, air is
                // overhead, or a building was just destroyed, pause the
                // scheduled development steps for repair/AA/tower cover, then
                // resume the plan where it left off.
                if (!assigned && baseEmergency) {
                    bool did = false;
                    if (tryRepair(b, energyLow, usedRepairs)) did = true;
                    if (!did && (enemyAir > 0 || enemyAirNear > 0) &&
                        (nAA + pendAA) < std::max(1, desiredAA) &&
                        tryAA(b)) {
                        pendAA++; did = true;
                    }
                    if (!did && (nDefense + pendDef) < std::max(1, desiredDefense) &&
                        tryDefense(b)) {
                        pendDef++; did = true;
                    }
                    if (did) {
                        assigned = true;
                        if (frame - lastOpeningEmergencyLogFrame >= 600) {
                            lastOpeningEmergencyLogFrame = frame;
                            char ebuf[192];
                            std::snprintf(ebuf, sizeof(ebuf),
                                          "opening preempted: base emergency at %.1fs (danger=%d airNear=%d recentLoss=%d aa=%d/%d def=%d/%d)",
                                          float(frame) / 30.0f, int(inDanger),
                                          enemyAirNear, int(recentLoss),
                                          nAA + pendAA, desiredAA,
                                          nDefense + pendDef, desiredDefense);
                            log(ebuf);
                        }
                    }
                }
                // Advance the first unmet build step; if it is blocked right
                // now, try later steps in order rather than idling the builder.
                for (int pi = 0; !assigned && pi < int(sizeof(kOpenPlan) / sizeof(kOpenPlan[0])); ++pi) {
                    if (assigned) break;
                    if (openingPlanSkipped.count(pi) || openingPlanDone.count(pi)) continue;
                    const OpenStep& s = kOpenPlan[pi];
                    if (openStepSatisfied(s)) { openingPlanDone.insert(pi); continue; }
                    if (!runOpenStep(s.kind)) continue;
                    assigned = true;
                    if (openingBuildLogCount < 120) {
                        openingBuildLogCount++;
                        std::string sn;
                        switch (s.kind) {
                            case 'F': sn = defName(factoryDef); break;
                            case 'M': sn = defName(mexDef); break;
                            case 'P': {
                                int d = (preferWind && windDef >= 0) ? windDef
                                        : (solarDef >= 0 ? solarDef : energyDef);
                                sn = defName(d);
                                break;
                            }
                            case 'D': sn = defName(defenseDef); break;
                            case 'C': sn = defName(converterDef); break;
                            case 'A': sn = defName(advEnergyDef); break;
                            case 'Q': sn = defName(aaDef); break;
                            case 'R': sn = defName(radarDef); break;
                            case 'N': sn = defName(nanoDef); break;
                            case 'S': sn = defName(energyStorageDef); break;
                            default: sn = "?"; break;
                        }
                        char lob[180];
                        std::snprintf(lob, sizeof(lob),
                                      "build order #%d: %s (%c target %d)",
                                      openingBuildLogCount, sn.c_str(), s.kind, s.target);
                        log(lob);
                    }
                    break;
                }
                // Deadlock fallback when a scheduled site is blocked: keep the
                // lab bootstrap and a trickle of power/extractors moving.
                if (!assigned && nFactory == 0 && (nFactory + pendFactory) < 1) {
                    assigned = tryFactory(b);
                    if (assigned) pendFactory++;
                }
                if (!assigned && nFactory == 0 && nBasicPower < 1 && !energyStalled) {
                    int use = (preferWind && windDef >= 0) ? windDef : solarDef;
                    assigned = tryEnergy(b, use, true);
                    if (!assigned && use != windDef && windDef >= 0)
                        assigned = tryEnergy(b, windDef, true);
                    if (assigned) pendEnergy++;
                }
                if (!assigned && nFactory == 0 && (nMex + pendMex) < 1) {
                    assigned = tryMex(b);
                    if (assigned) pendMex++;
                }
                if (!assigned && nFactory >= 1 && energyLow) {
                    assigned = tryEnergy(b);
                    if (assigned) pendEnergy++;
                }
                if (!assigned && nFactory >= 1 && !isCom &&
                    (nMex + pendMex) < std::min(totalMetalSpots, 3 + int(frame / 900))) {
                    assigned = tryMex(b);
                    if (assigned) pendMex++;
                }
            }

            int totalSpots = int(metalSpotsByHome.size());
            int mexCap = std::min(totalSpots,
                                  std::max(36, (totalSpots * 3) / 4));
            int desiredMex = std::min(mexCap,
                                      4 + int(std::min(60.0f, std::max(0.0f, mIncome) * 0.45f)) +
                                          nCtors / 2 + int(frame / 900));
            int earlyMexTarget = desiredMex;

            // Production buildings are strategic capacity rather than routine
            // support: keep them ahead of the priced support election once
            // their target is unlocked and nano-supported.
            if (!assigned && (nFactory + pendFactory) < desiredFactories) {
                assigned = tryFactory(b);
                if (assigned) pendFactory++;
            }
            if (!assigned && (nAirFactory + pendAirFactory) < desiredAirFactory) {
                assigned = tryAirFactory(b);
                if (assigned) pendAirFactory++;
            }
            if (!assigned && !groundThreatNearBase && (nHoverFactory + pendingCount(20)) < desiredHoverFactory) {
                assigned = tryHoverFactory(b);
            }
            if (!assigned && !groundThreatNearBase && (nNavalFactory + pendNavalFactory) < desiredNavalFactory) {
                assigned = tryNavalFactory(b);
                if (assigned) pendNavalFactory++;
            }
            if (!assigned && !groundThreatNearBase &&
                (nGant + pendGant) < desiredGant) {
                assigned = tryGantry(b);
                if (assigned) pendGant++;
            }
            if (!assigned && (nAdvAirFactory + pendAdvAirFactory) < desiredAdvAirFactory) {
                assigned = tryAdvAirFactory(b);
                if (assigned) pendAdvAirFactory++;
            }

            // Critical repair preemption: a badly damaged shield, anti-nuke,
            // strategic building or factory/air plant pulls one idle builder
            // before optional market projects.
            if (!assigned && openingDone) {
                const UnitInfo* criticalDamaged = nullptr;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt || u.maxHealth <= 0.0f ||
                        u.health >= u.maxHealth * 0.45f)
                        continue;
                    if (dist2D(u.x, u.z, home[0], home[2]) > 2600.0f) continue;
                    bool critical = u.isFactory || u.def == shieldDef ||
                                    u.def == antinukeDef || u.def == nukeDef ||
                                    u.def == lrpcDef || u.def == fusionDef ||
                                    u.def == advancedFusionDef ||
                                    u.def == gantDef || u.def == airFactoryDef ||
                                    u.def == advAirFactoryDef ||
                                    u.def == navalFactoryDef;
                    if (critical) { criticalDamaged = &u; break; }
                }
                if (criticalDamaged && tryRepair(b, energyLow, usedRepairs))
                    assigned = true;
            }

            // Forward field reclaim: a constructor standing near reclaimable
            // field features far from home clears them before taking a new
            // market job.
            if (!assigned && tryFieldReclaimNearby(b)) assigned = true;

            // Direct core-growth priorities run before the scored market:
            // power stalls, build-power towers, extractor expansion and
            // conversion never wait behind a heuristic score comparison. Each
            // category is capped to a small in-flight quota and advanced T2
            // builders are not allowed to disappear into extractor upgrades
            // forever, so tech/power/support cannot starve behind basic work.
            if (!assigned && openingDone) {
                int maxPendingMex = std::clamp(2 + nCtors / 2, 2, 16);
                int nanoQuota = std::max(1, std::min(4, 1 + nFactory));
                int nanoNow = nNano + pendNano;
                int nanoFloorTarget = std::min(
                    desiredNano, (nanoDef >= 0 ? 2 : 0) + nFactory + nAdvFactory);
                bool t2TechBuilder =
                    (advMexDef >= 0 && canBuilderBuild(b.def, advMexDef)) ||
                    (fusionDef >= 0 && canBuilderBuild(b.def, fusionDef));
                if (allowBasicPower && (energyLow || powerDeficit) &&
                    pendEnergy < 3 && tryEnergy(b)) {
                    assigned = true; pendEnergy++;
                }
                // First advanced-power reactors are needed by the T2 gate and
                // to end basic power stagnation; cap in-flight work so other
                // builders still reach defense/market jobs.
                int advPowerFloor = std::min(
                    desiredAdvEnergy,
                    (energyLow || powerDeficit) ? 4 : 2);
                if (!assigned && advEnergyDef >= 0 &&
                    canBuilderBuild(b.def, advEnergyDef) &&
                    pendAdvEnergy < 2 &&
                    (nAdvEnergy + pendAdvEnergy) < advPowerFloor &&
                    tryAdvEnergy(b)) {
                    assigned = true; pendAdvEnergy++;
                }
                if (!assigned && t2TechBuilder) {
                    int fusionGap = std::max(0, desiredFusion - (nFusion + pendFusion));
                    if (fusionDef >= 0 && canBuilderBuild(b.def, fusionDef) &&
                        !groundThreatNearBase && fusionGap > 0 &&
                        (nAdvEnergy + pendAdvEnergy) >= 1 &&
                        pendFusion < std::min(2, fusionGap)) {
                        if (tryFusion(b)) {
                            assigned = true; pendFusion++;
                        }
                    }
                    if (!assigned && advNanoDef >= 0 && nAdvFactory >= 1 &&
                        canBuilderBuild(b.def, advNanoDef) && mIncome >= 35.0f &&
                        pendAdvNano < 2 &&
                        (nAdvNano + pendAdvNano) <
                            std::min(desiredAdvNano, 2 + nAdvFactory * 2)) {
                        if (tryNano(b, advNanoDef)) {
                            assigned = true; pendAdvNano++;
                        }
                    }
                    int pendingUp = pendingCount(12);
                    int maxPendingUpgrades =
                        std::max(1, std::min(4, (nCtors + 1) / 2));
                    if (!assigned && advMexDef >= 0 &&
                        canBuilderBuild(b.def, advMexDef) &&
                        (nAdvMex + pendingUp) < nMex &&
                        pendingUp < maxPendingUpgrades) {
                        assigned = tryMexUpgrade(b);
                    }
                }
                if (!assigned && energyStorageDef >= 0 &&
                    nEnergyStorageNow < desiredEnergyStorage &&
                    tryStorage(b, energyStorageDef, 25)) {
                    assigned = true; nEnergyStorageNow++;
                }
                if (!assigned && metalStorageDef >= 0 &&
                    nMetalStorageNow < desiredMetalStorage &&
                    tryStorage(b, metalStorageDef, 26)) {
                    assigned = true; nMetalStorageNow++;
                }
                // Basic constructors keep a floor of build-power and expansion
                // work direct, but leave roughly one third of idle hands to the
                // priced market so defense, radar, extra towers and tech are
                // never starved behind core jobs. T2 tech builders go straight
                // to the market once their advanced tasks are satisfied.
                if (!assigned && !t2TechBuilder &&
                    routineDirectUsed < maxRoutineDirect) {
                    if (nanoDef >= 0 && nFactory >= 1 &&
                        pendNano < nanoQuota &&
                        (factoryNanoDeficit() > 0 || nanoNow < nanoFloorTarget)) {
                        if (tryNano(b)) {
                            assigned = true; pendNano++;
                        }
                    }
                    if (!assigned && nFactory >= 1 &&
                        (nMex + pendMex) < desiredMex &&
                        pendMex < maxPendingMex && tryMex(b)) {
                        assigned = true; pendMex++;
                    }
                    int stableConvNow =
                        (t2ConvSwitch ? nAdvConverter : nConverter) + pendConverter;
                    if (!assigned && allowConverter &&
                        stableConvNow < desiredConverters && pendConverter < 2 &&
                        tryConverter(b)) {
                        assigned = true; pendConverter++;
                    }
                    if (assigned) routineDirectUsed++;
                }
            }

            // Compact builder market: each idle builder evaluates feasible
            // jobs with gain/cost-style scores including walk distance and a
            // mild role preference, then executes the best one. No single
            // category can starve another and every idle builder picks the
            // job that fits where it is standing.
            if (!assigned && openingDone) {
                WorkerRole role = WorkerRole::Support;
                if (auto rit = workerRoles.find(b.id); rit != workerRoles.end())
                    role = rit->second;
                auto roleBias = [&](WorkerRole want) -> float {
                    if (role == want) return 1.55f;
                    return (role == WorkerRole::Support) ? 1.0f : 0.72f;
                };
                float ecoX = home[0], ecoZ = home[2];
                economyClusterAnchor(ecoX, ecoZ);
                float facX = home[0], facZ = home[2];
                factoryClusterAnchor(facX, facZ);
                float protectedCore = protectedValueNear(facX, facZ, 620.0f);
                float coverFactor = Defense::coverageValueFactor(
                    protectedCore, threatAt(facX, facZ));
                float energyToMetal = 0.0143f;
                if (converterDef >= 0) {
                    auto cdit = defs.find(converterDef);
                    if (cdit != defs.end() && cdit->second.converterRatio > 0.0001f)
                        energyToMetal = cdit->second.converterRatio;
                }
                auto defBuildSec = [&](int defId, float fallback) -> float {
                    auto mit = measuredBuildSec.find(defId);
                    if (mit != measuredBuildSec.end() && mit->second > 0.5f)
                        return std::clamp(mit->second, 1.5f, 240.0f);
                    auto dit = defs.find(defId);
                    if (dit == defs.end()) return fallback;
                    float bp = dit->second.buildSpeed > 0.5f ? dit->second.buildSpeed : 4.0f;
                    float bt = dit->second.buildTime;
                    return bt > 1.0f ? std::min(180.0f, std::max(1.5f, bt / bp)) : fallback;
                };
                auto energyGainOf = [&](int defId) -> float {
                    auto dit = defs.find(defId);
                    if (dit == defs.end()) return 0.05f;
                    float em = dit->second.energyMake;
                    if (em <= 0.01f) em = std::max(0.0f, -dit->second.energyUpkeep);
                    if (em <= 0.01f && dit->second.windGen > 0.01f)
                        em = dit->second.windGen * avgWind;
                    return std::max(0.03f, em * energyToMetal);
                };
                float workerCount = 0.0f;
                float bpSum = 0.0f;
                for (const UnitInfo& x : ownUnits) {
                    if (!x.isMobileBuilder || x.beingBuilt) continue;
                    workerCount += 1.0f;
                    auto xd = defs.find(x.def);
                    if (xd != defs.end()) bpSum += std::max(1.0f, xd->second.buildSpeed);
                }
                float priceWage = std::max(0.5f, mIncome /
                    std::max(1.0f, workerCount));
                auto etaPriority = [&](int defId, float gainM, float walkSec) -> float {
                    if (defId < 0 || gainM <= 0.0f) return 1.0f;
                    auto dit = defs.find(defId);
                    if (dit == defs.end()) return 1.0f;
                    const DefInfo& d = dit->second;
                    float cost = std::max(1.0f, d.costMetal +
                        std::max(0.0f, d.costEnergy) * energyToMetal);
                    float buildSec = defBuildSec(defId, 20.0f);
                    float risk = Market::tripRisk(effectiveThreatAt(ecoX, ecoZ), walkSec);
                    Market::JobPrice jp = Market::priceJob(
                        gainM * 8.0f, d.costMetal, d.costEnergy, energyToMetal,
                        buildSec, walkSec, risk, priceWage, mIncome, 300.0f);
                    float baseVal = gainM / cost;
                    float ratio = (jp.value > 0.00001f && baseVal > 0.00001f)
                                      ? jp.value / baseVal : 0.0f;
                    float factor = std::clamp(std::sqrt(std::max(0.05f, ratio)) * 0.75f,
                                              0.55f, 1.45f);
                    return factor;
                };
                if (frame - lastPriceContextLogFrame >= 600) {
                    lastPriceContextLogFrame = frame;
                    char pcbuf[210];
                    std::snprintf(pcbuf, sizeof(pcbuf),
                                  "price context: wage=%.2f energyPrice=%.4f builders=%.0f bp=%.1f horizon=300",
                                  priceWage, energyToMetal, workerCount, bpSum);
                    log(pcbuf);
                }
                auto walkPenalty = [&](float tx, float tz) -> float {
                    return dist2D(b.x, b.z, tx, tz) * 0.025f;
                };
                auto mkScore = [&](float base, float anchorX, float anchorZ,
                                   WorkerRole want) -> float {
                    float walkDist = dist2D(b.x, b.z, anchorX, anchorZ);
                    float walkSec = walkDist /
                                    std::max(1.0f, defs[b.def].speed);
                    float risk = Market::tripRisk(effectiveThreatAt(anchorX, anchorZ), walkSec);
                    return (base - walkDist * 0.025f) * risk * roleBias(want);
                };

                float energyGap = std::max(0.0f, float(desiredEnergy - (nEnergy + pendEnergy)));
                bool needEnergy = allowBasicPower && (nFactory >= 1) &&
                    (energyLow || powerDeficit || energyGap > 0.0f);
                bool canBasicEnergy = needEnergy && solarDef >= 0;

                int stableConvHave = (t2ConvSwitch ? nAdvConverter : nConverter) + pendConverter;
                bool wantConverter = allowConverter && stableConvHave < desiredConverters;
                int convGap = std::max(0, desiredConverters - stableConvHave);

                int nanoHave = nNano + pendNano;
                int nanoDeficit = factoryNanoDeficit();
                bool wantAdvNano = advNanoDef >= 0 && nAdvFactory >= 1 &&
                                   mIncome >= 70.0f &&
                                   (nAdvNano + pendAdvNano) < desiredAdvNano;
                bool wantAdvNanoForB = wantAdvNano &&
                                       canBuilderBuild(b.def, advNanoDef);
                bool wantNano = nanoDef >= 0 && nFactory >= 1 &&
                    (nanoHave < desiredNano ||
                     (nanoHave < 40 && nanoDeficit > 0) || wantAdvNanoForB);

                int defGap = std::max(0, desiredDefense - baseDefenseTowerCount());
                int aaGap = std::max(0, desiredAA - (nAA + pendAA));
                int radarGap = std::max(0, radarTarget - (nRadar + pendRadar));
                int jamGap = std::max(0, desiredJammer - (nJammer + pendJammer));
                int advPowGap = std::max(0, desiredAdvEnergy - (nAdvEnergy + pendAdvEnergy));
                int fusionGap = std::max(0, desiredFusion - (nFusion + pendFusion));
                int advFusionGap = std::max(0, desiredAdvFusion - (nAdvFusionNow + pendAdvFusion));
                int lrpcGap = std::max(0, desiredLRPC - (nLRPC + pendLRPC));
                int nukeGap = std::max(0, desiredNuke - (nNuke + pendNuke));
                int antiGap = std::max(0, desiredAntinuke - (nAntinuke + pendAntinuke));
                int enemyArty = 0;
                for (const EnemyInfo& e : enemies)
                    if (e.role == UnitRole::Artillery) enemyArty++;
                int desiredShield = (shieldDef >= 0 && nAdvFactory >= 1 &&
                                     mIncome >= 55.0f &&
                                     (inDanger || enemyArty > 0 || strategyMode == 2))
                                        ? 1 + (nAdvFactory >= 2 ? 1 : 0) +
                                              (effIncome >= 180.0f ? 1 : 0)
                                        : 0;
                desiredShield = std::min(desiredShield, 3);
                bool wantShield = nShield + nShieldPending < desiredShield;
                bool wantCoastal = hasWaterNear && nNavalFactory >= 1 &&
                                   (defenseDef >= 0 || aaDef >= 0);
                bool canUpgrade = advMexDef >= 0 && nAdvFactory >= 1 &&
                                  canBuilderBuild(b.def, advMexDef);
                bool wantMex = nFactory >= 1 && nMex + pendMex < earlyMexTarget;

                bool deferStrategic = groundThreatNearBase;
                if (deferStrategic &&
                    (nukeGap > 0 || lrpcGap > 0 || fusionGap > 0 ||
                     advFusionGap > 0 || (nGant + pendGant) < desiredGant) &&
                    frame - lastStrategicDeferLogFrame >= 600) {
                    lastStrategicDeferLogFrame = frame;
                    char sdbuf[190];
                    std::snprintf(sdbuf, sizeof(sdbuf),
                                  "strategic defer: ground threat near base (nuke=%d lrpc=%d fusion=%d gantry=%d)",
                                  nukeGap, lrpcGap, fusionGap,
                                  std::max(0, desiredGant - (nGant + pendGant)));
                    log(sdbuf);
                }

                struct Job { int id; float score; };
                std::vector<Job> jobs;
                auto addJob = [&](int id, float score) {
                    if (score <= 0.0f) return;
                    if (id >= 0 && id < 17) {
                        // Congestion spreading: several idle hands should not
                        // all choose the same top category on one tick.
                        score /= 1.0f + 0.22f * float(jobPicked[id]);
                        auto jit = builderLastJobKind.find(b.id);
                        auto fit = builderLastJobFrame.find(b.id);
                        if (jit != builderLastJobKind.end() &&
                            fit != builderLastJobFrame.end() &&
                            jit->second == id && frame - fit->second <= 900)
                            score *= 1.16f;
                    }
                    jobs.push_back({id, score});
                };
                if (needEnergy && canBasicEnergy) {
                    float s = (powerDeficit ? 520.0f : 0.0f) +
                              (energyLow ? 180.0f : 0.0f) + energyGap * 22.0f +
                              (nEnergy + pendEnergy < 4 ? 120.0f : 0.0f);
                    int edef = solarDef >= 0 ? solarDef : energyDef;
                    float gainM = energyGainOf(edef);
                    float walk = dist2D(b.x, b.z, ecoX, ecoZ) /
                                 std::max(1.0f, defs[b.def].speed);
                    float ef = etaPriority(edef, gainM, walk);
                    addJob(0, mkScore(s * ef * spendProfile.economy, ecoX, ecoZ, WorkerRole::Power));
                }
                if (wantConverter) {
                    float s = 55.0f + float(convGap) * 38.0f +
                              (stableConvHave == 0 ? 80.0f : 0.0f);
                    float capGain = 0.5f;
                    if (converterDef >= 0) {
                        auto cdit = defs.find(converterDef);
                        if (cdit != defs.end())
                            capGain = cdit->second.converterCapacity *
                                      cdit->second.converterRatio;
                    }
                    float walk = dist2D(b.x, b.z, ecoX, ecoZ) /
                                 std::max(1.0f, defs[b.def].speed);
                    float ef = etaPriority(converterDef, std::max(0.05f, capGain), walk);
                    addJob(1, mkScore(s * ef * spendProfile.economy,
                                      ecoX, ecoZ, WorkerRole::Converter));
                }
                if (wantNano) {
                    float s = 45.0f + float(nanoDeficit) * 150.0f +
                              float(std::max(0, desiredNano - nanoHave)) * 18.0f;
                    addJob(2, mkScore(s * spendProfile.buildPower, facX, facZ, WorkerRole::Support));
                }
                bool wantOuterTower = farUnguarded > 0 &&
                                      countOuterTowers() < outerTowerLimit();
                if (nFactory >= 1 && (defGap > 0 || wantOuterTower)) {
                    float s = float(std::max(defGap, 1)) * 24.0f +
                              (inDanger ? 200.0f : 0.0f) +
                              float(wantOuterTower ? farUnguarded : 0) * 18.0f;
                    if (wantOuterTower && baseDefenseTowerCount() <
                        std::min(desiredDefense, 6))
                        s *= 0.35f;
                    addJob(3, mkScore(s * coverFactor * spendProfile.defense,
                                      facX, facZ, WorkerRole::Support));
                }
                if (nFactory >= 1 && aaGap > 0) {
                    float s = float(aaGap) * 30.0f +
                              ((enemyAir > 0 || enemyAirNear > 0) ? 360.0f : 0.0f) +
                              (nAA == 0 ? 90.0f : 0.0f);
                    addJob(4, mkScore(s * coverFactor * spendProfile.airDefense,
                                      facX, facZ, WorkerRole::Support));
                }
                if (radarGap > 0) {
                    float s = float(radarGap) * 20.0f + (nRadar == 0 ? 90.0f : 0.0f);
                    addJob(5, mkScore(s * coverFactor * spendProfile.sense,
                                      facX, facZ, WorkerRole::Support));
                }
                if (jamGap > 0) {
                    float s = float(jamGap) * 18.0f;
                    addJob(6, mkScore(s * coverFactor * spendProfile.sense,
                                      facX, facZ, WorkerRole::Support));
                }
                if (advPowGap > 0) {
                    float s = 40.0f + float(advPowGap) * 24.0f +
                              ((energyLow || powerDeficit) ? 300.0f : 0.0f);
                    float walk = dist2D(b.x, b.z, ecoX, ecoZ) /
                                 std::max(1.0f, defs[b.def].speed);
                    float ef = etaPriority(advEnergyDef, energyGainOf(advEnergyDef), walk);
                    addJob(7, mkScore(s * ef * spendProfile.economy,
                                      ecoX, ecoZ, WorkerRole::Power));
                }
                if (fusionGap > 0 && !deferStrategic &&
                    (nAdvEnergy + pendAdvEnergy) >= 1) {
                    float s = 55.0f + float(fusionGap) * 34.0f +
                              ((energyLow || powerDeficit) ? 300.0f : 0.0f);
                    float walk = dist2D(b.x, b.z, ecoX, ecoZ) /
                                 std::max(1.0f, defs[b.def].speed);
                    float ef = etaPriority(fusionDef, energyGainOf(fusionDef), walk);
                    addJob(8, mkScore(s * ef * spendProfile.economy,
                                      ecoX, ecoZ, WorkerRole::Power));
                }
                if (advFusionGap > 0 && !deferStrategic) {
                    float s = 75.0f + float(advFusionGap) * 45.0f +
                              ((energyLow || powerDeficit) ? 320.0f : 0.0f);
                    float walk = dist2D(b.x, b.z, ecoX, ecoZ) /
                                 std::max(1.0f, defs[b.def].speed);
                    float ef = etaPriority(advancedFusionDef,
                                           energyGainOf(advancedFusionDef), walk);
                    addJob(16, mkScore(s * ef * spendProfile.economy,
                                       ecoX, ecoZ, WorkerRole::Power));
                }
                if (antiGap > 0) {
                    float s = 35.0f + float(antiGap) * 24.0f;
                    addJob(9, mkScore(s, facX, facZ, WorkerRole::Support));
                }
                if (lrpcGap > 0 && !deferStrategic) {
                    float s = 35.0f + float(lrpcGap) * 24.0f;
                    addJob(10, mkScore(s, facX, facZ, WorkerRole::Support));
                }
                if (nukeGap > 0 && !deferStrategic) {
                    float s = 30.0f + float(nukeGap) * 22.0f;
                    addJob(11, mkScore(s, facX, facZ, WorkerRole::Support));
                }
                if (canUpgrade) {
                    addJob(12, mkScore(230.0f, home[0], home[2], WorkerRole::Extractor));
                }
                if (wantShield) {
                    float s = 70.0f + (inDanger ? 220.0f : 0.0f) -
                              walkPenalty(facX, facZ) * 40.0f;
                    addJob(14, std::max(20.0f, s) * coverFactor * spendProfile.defense);
                }
                if (wantCoastal) {
                    float s = 38.0f + (inDanger ? 80.0f : 0.0f) +
                              ((enemyAir > 0 || enemyAirNear > 0) ? 120.0f : 0.0f) -
                              walkPenalty(waterPoint[0], waterPoint[1]) * 80.0f;
                    addJob(15, std::max(10.0f, s));
                }
                if (wantMex) {
                    bool belowGoal = (nMex + pendMex) < desiredMex;
                    float s = 80.0f + (belowGoal ? 110.0f : 0.0f) +
                              (totalSpots - nMex > 0 ? 30.0f : 0.0f);
                    float mfr = 0.6f;
                    if (mexDef >= 0) mfr = std::max(0.15f, defs[mexDef].extractsMetal * 3.0f);
                    float mexWalk = dist2D(b.x, b.z, home[0], home[2]);
                    for (int idx : metalSpotsByHome) {
                        if (spotClaimedCached(idx)) continue;
                        float d = dist2D(b.x, b.z, spotX(idx), spotZ(idx));
                        if (d < mexWalk) mexWalk = d;
                    }
                    float walk = mexWalk / std::max(1.0f, defs[b.def].speed);
                    float ef = etaPriority(mexDef, mfr, walk);
                    float shareMul = mapSharePressure;
                    addJob(13, mkScore(s * ef * shareMul * spendProfile.economy,
                                       home[0], home[2], WorkerRole::Extractor));
                }
                std::sort(jobs.begin(), jobs.end(), [](const Job& a, const Job& jb) {
                    if (a.score != jb.score) return a.score > jb.score;
                    return a.id < jb.id;
                });
                for (const Job& j : jobs) {
                    if (assigned) break;
                    if (j.id == 0) {
                        assigned = tryEnergy(b);
                        if (!assigned && solarDef >= 0 && solarDef != energyDef)
                            assigned = tryEnergy(b, solarDef);
                        if (assigned) pendEnergy++;
                    } else if (j.id == 1) {
                        assigned = tryConverter(b);
                        if (assigned) pendConverter++;
                    } else if (j.id == 2) {
                        bool willAdvNano = advNanoDef >= 0 && nAdvFactory >= 1 &&
                                           mIncome >= 35.0f &&
                                           (nAdvNano + pendAdvNano) < desiredAdvNano &&
                                           canBuilderBuild(b.def, advNanoDef);
                        assigned = tryNano(b);
                        if (assigned) {
                            if (willAdvNano) pendAdvNano++;
                            else pendNano++;
                        }
                    } else if (j.id == 3) {
                        assigned = tryDefense(b);
                        if (assigned) pendDef++;
                    } else if (j.id == 4) {
                        assigned = tryAA(b);
                        if (assigned) pendAA++;
                    } else if (j.id == 5) {
                        assigned = tryRadar(b);
                        if (assigned) pendRadar++;
                    } else if (j.id == 6) {
                        assigned = tryJammer(b);
                        if (assigned) pendJammer++;
                    } else if (j.id == 7) {
                        assigned = tryAdvEnergy(b);
                        if (assigned) pendAdvEnergy++;
                    } else if (j.id == 8) {
                        assigned = tryFusion(b);
                        if (assigned) pendFusion++;
                    } else if (j.id == 9) {
                        assigned = tryAntinuke(b);
                        if (assigned) pendAntinuke++;
                    } else if (j.id == 10) {
                        assigned = tryLRPC(b);
                        if (assigned) pendLRPC++;
                    } else if (j.id == 11) {
                        assigned = tryNuke(b);
                        if (assigned) pendNuke++;
                    } else if (j.id == 12) {
                        assigned = tryMexUpgrade(b);
                    } else if (j.id == 13) {
                        assigned = tryMex(b);
                        if (assigned) pendMex++;
                    } else if (j.id == 14) {
                        assigned = tryShield(b);
                    } else if (j.id == 15) {
                        bool coastalAA = false;
                        assigned = tryCoastalDefense(b, &coastalAA);
                        if (assigned) {
                            if (coastalAA) pendAA++;
                            else pendDef++;
                        }
                    } else if (j.id == 16) {
                        assigned = tryAdvFusion(b);
                        if (assigned) {
                            pendAdvFusion++;
                            decisions.hit(DecisionCounters::FUSION);
                        }
                    }
                    if (assigned) {
                        chosenJobId = j.id;
                        if (j.id == 14) decisions.hit(DecisionCounters::SHIELD);
                        else if (j.id == 15) decisions.hit(DecisionCounters::COASTAL);
                        else if (j.id == 16) {}
                        else decisions.hit(j.id);
                    }
                }
            }
            if (chosenJobId >= 0) {
                if (chosenJobId < 17) jobPicked[chosenJobId]++;
                jobPickedTotal++;
                builderLastJobKind[b.id] = chosenJobId;
                builderLastJobFrame[b.id] = frame;
            }
            // Damaged units/buildings get repaired before optional reclaiming.
            if (!assigned) {
                assigned = tryRepair(b, energyLow, usedRepairs);
            }
            // Nothing else to do: clear reclaimable features near the base for
            // extra metal/energy and free build space.
            if (!assigned) {
                assigned = tryReclaim(b, energyLow, usedFeatures);
            }
            // Do not stop at the first builder that has nothing it can do:
            // another idle builder (e.g. a different constructor type) may be
            // able to perform the task.
            if (!assigned) continue;
        }
        activeBuilderId = -1;
        if (frame - lastExpansionLedgerLogFrame >= 900) {
            lastExpansionLedgerLogFrame = frame;
            int openSpots = 0, ownSpots = 0, hotSpots = 0, recentLost = 0;
            for (int idx : metalSpotsByHome) {
                if (spotClaimedCached(idx)) { ownSpots++; continue; }
                openSpots++;
            }
            for (float h : spotHeat) if (h > 0.5f) hotSpots++;
            for (int lf : spotLostFrame) if (frame - lf <= 3600) recentLost++;
            char elbuf[220];
            std::snprintf(elbuf, sizeof(elbuf),
                          "expansion ledger: own=%d open=%d hot=%d recentLost=%d enemySeen=%d pressure=%.2f target=0.50",
                          ownSpots, openSpots, hotSpots, recentLost,
                          mapShareEnemyMexSeen, mapSharePressure);
            log(elbuf);
        }
        if (frame - lastPerfLogFrame >= 1800) {
            lastPerfLogFrame = frame;
            char pfbuf[360];
            std::snprintf(pfbuf, sizeof(pfbuf),
                          "perf: units=%zu enemies=%zu spots=%zu builders=%d pending=%d groups=%d sentOrders=%d placeCells=%d placeCap=%d builderCap=%d cpuGuard=%lld spotClaimRebuilds=%lld spotMemoHits=%lld",
                          ownUnits.size(), enemies.size(), metalSpotsByHome.size(),
                          int(idle.size()), int(pending.size()),
                          int(enemyMobileMemory.size()),
                          int(sentFactoryOrders.size()), placementCellsThisTick,
                          placementCellsPerTickLimit, builderBatchLimit,
                          cpuGuardEvents, spotClaimRebuilds, spotMemoHits);
            log(pfbuf);
        }
        if (jobPickedTotal > 0 && frame - lastMarketSummaryLogFrame >= 600) {
            lastMarketSummaryLogFrame = frame;
            char mkbuf[220];
            std::snprintf(mkbuf, sizeof(mkbuf),
                          "market: picks=%d e=%d c=%d n=%d p=%d d=%d aa=%d tech=%d mex=%d up=%d",
                          jobPickedTotal, jobPicked[0], jobPicked[1], jobPicked[2],
                          jobPicked[3], jobPicked[4], jobPicked[5],
                          jobPicked[7] + jobPicked[8] + jobPicked[16],
                          jobPicked[13], jobPicked[12]);
            log(mkbuf);
        }
    }

    int constructorScore(const DefInfo& d) const {
        if (!d.buildOptionsKnown) return 10;
        auto has = [&](int id) {
            if (id < 0) return false;
            return std::find(d.buildOptions.begin(), d.buildOptions.end(), id) != d.buildOptions.end();
        };
        int keys = 0;
        // Prefer the full construction bot (armack/corack) that can build T2
        // mexes, fusion, gantry, anti-nuke, nuke and LRPC over the cheap
        // combat-engineer builder (armfark/corfast) whose build list is only
        // a small subset of T1 utility structures.
        for (int id : {advMexDef, fusionDef, gantDef, antinukeDef, nukeDef, lrpcDef}) {
            if (has(id)) keys++;
        }
        for (int id : {energyDef, advEnergyDef, factoryDef, mexDef, radarDef, defenseDef, nanoDef}) {
            if (has(id)) keys++;
        }
        int breadth = std::min(20, int(d.buildOptions.size()) / 2);
        // Amphibious construction vehicles have more build options but are
        // slower, shorter-ranged and much more expensive in energy; prefer the
        // normal land constructor for early expansion/power/build work.
        int amphibiousPenalty = (d.maxWaterDepth >= 100.0f) ? 15 : 0;
        return keys * 10 + breadth - amphibiousPenalty;
    }

    void getFactoryPlan(int facDef, int& ctorDef, std::vector<int>& combat) const {
        ctorDef = -1;
        combat.clear();
        auto it = defs.find(facDef);
        if (it == defs.end()) return;
        int bestScore = -1;
        float bestCost = 1e30f;
        bool bestAmphibious = false;
        for (int opt : it->second.buildOptions) {
            auto jt = defs.find(opt);
            if (jt == defs.end()) continue;
            const DefInfo& d = jt->second;
            if (!sameFaction(d) || d.costMetal <= 0.0f) continue;
            if (d.isBuilder && d.speed > 1.0f) {
                if (!isRealConstructorDef(d.id)) continue;
                int score = constructorScore(d);
                bool amphibious = d.maxWaterDepth >= 100.0f;
                // Prefer the faster/cheaper land constructor when a factory
                // offers both (e.g. armcv over armbeaver); amphibious builders
                // are still selected when they are the only option.
                bool better = ctorDef < 0;
                if (!better) {
                    if (!amphibious && bestAmphibious) better = true;
                    else if (amphibious == bestAmphibious &&
                             (score > bestScore ||
                              (score == bestScore && d.costMetal < bestCost)))
                        better = true;
                }
                if (better) {
                    ctorDef = d.id;
                    bestScore = score;
                    bestCost = d.costMetal;
                    bestAmphibious = amphibious;
                }
            } else if (!d.isBuilder && d.canAttack && d.speed > 1.0f) {
                combat.push_back(d.id);
            }
        }
        std::sort(combat.begin(), combat.end(), [&](int a, int b) {
            return defs.at(a).costMetal < defs.at(b).costMetal;
        });
    }

    bool isProducingDef(int unitId, int defId) const {
        if (defId < 0 || !cb->Unit_getCurrentCommands || !cb->Unit_CurrentCommand_getId)
            return false;
        int n = cb->Unit_getCurrentCommands(aiId, unitId);
        for (int i = 0; i < n && i < 8; ++i) {
            // Build commands use the negative unitDefId as their command id.
            if (cb->Unit_CurrentCommand_getId(aiId, unitId, i) == -defId) return true;
        }
        return false;
    }

    int countFactoriesProducingDef(int defId) const {
        int c = 0;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isFactory || u.beingBuilt) continue;
            if (isProducingDef(u.id, defId)) c++;
        }
        return c;
    }

    bool featureOrderCooling(int featureId) const {
        auto it = recentFeatureOrders.find(featureId);
        return it != recentFeatureOrders.end() && frame - it->second < 180;
    }

    void markFeatureOrder(int featureId) {
        recentFeatureOrders[featureId] = frame;
        if (recentFeatureOrders.size() > 512) {
            for (auto it = recentFeatureOrders.begin(); it != recentFeatureOrders.end();) {
                if (frame - it->second > 600) it = recentFeatureOrders.erase(it);
                else ++it;
            }
        }
    }

    int currentGuardTarget(int unitId) const {
        if (!cb->Unit_getCurrentCommands || !cb->Unit_CurrentCommand_getId ||
            !cb->Unit_CurrentCommand_getParams) return -1;
        int n = cb->Unit_getCurrentCommands(aiId, unitId);
        for (int i = 0; i < n && i < 8; ++i) {
            if (cb->Unit_CurrentCommand_getId(aiId, unitId, i) != KORG_CMD_GUARD) continue;
            float params[4] = {0, 0, 0, 0};
            int np = cb->Unit_CurrentCommand_getParams(aiId, unitId, i, params, 4);
            if (np >= 1) return int(params[0]);
        }
        return -1;
    }

    void runNanoAssist() {
        if (ownUnits.empty()) return;
        int commanderId = commanderUnitIds.empty() ? -1 : commanderUnitIds.front();
        // Cache guard orders once per tick: counting nano caretakers per
        // factory previously issued two engine command callbacks for every
        // nano/factory/unit combination on every tick.
        std::unordered_map<int, int> nanoGuardByUnit;
        std::unordered_map<int, int> nanoCountByTarget;
        for (const UnitInfo& v : ownUnits) {
            if (v.beingBuilt) continue;
            if (v.def != nanoDef && v.def != advNanoDef) continue;
            int gt = currentGuardTarget(v.id);
            nanoGuardByUnit[v.id] = gt;
            if (gt >= 0) nanoCountByTarget[gt]++;
        }
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || u.stunned) continue;
            bool isNano = (u.def == nanoDef || u.def == advNanoDef);
            bool isBase = isBaseBuilderDef(u.def);
            bool isDrone = isAssistDroneDef(u.def);
            if (!isNano && !isBase && !isDrone) continue;

            // Re-target support units to the nearest factory so BAR's base
            // builder turret and assist drones help around the base instead of
            // following the commander while it is away. Nanotc towers prefer
            // the nearest factory too; base-builder/drones fall back to the
            // commander only when no factory exists yet.
            const UnitInfo* best = nullptr;
            float bestD = 1e30f;
            float supportRange = 0.0f;
            auto dit = defs.find(u.def);
            if (dit != defs.end()) supportRange = dit->second.buildDistance;
            bool immobileSupport = isBase || (dit != defs.end() && dit->second.speed <= 1.0f);
            // Nano towers first assist the nearest unfinished friendly building
            // in range (prioritising nukes/strategic sites), so a cluster of
            // towers speeds up a nearby silo or T2 structure under construction.
            bool nanoRepair = false;
            if (isNano) {
                // A working factory queue pulls the nanite towers in its reach
                // off base construction: producing units continuously is worth
                // more than finishing a marginal building. Distribute towers
                // across active factories so one line does not hoard them all.
                const UnitInfo* bestFac = nullptr;
                float bestFacScore = 1e30f;
                for (const UnitInfo& f : ownUnits) {
                    if (!f.isFactory || f.beingBuilt || f.isMobileBuilder) continue;
                    float fd = dist2D(u.x, u.z, f.x, f.z);
                    if (supportRange > 0.0f && fd > supportRange * 0.95f) continue;
                    if (f.commands <= 0) continue;
                    int assigned = 0;
                    auto cntIt = nanoCountByTarget.find(f.id);
                    if (cntIt != nanoCountByTarget.end()) assigned = cntIt->second;
                    auto selfIt = nanoGuardByUnit.find(u.id);
                    if (selfIt != nanoGuardByUnit.end() && selfIt->second == f.id)
                        assigned--;
                    if (assigned < 0) assigned = 0;
                    int need = 2;
                    if (f.def == advFactoryDef || f.def == gantDef)
                        need = (f.def == gantDef) ? 9 : 4;
                    else if (f.def == airFactoryDef || f.def == advAirFactoryDef)
                        need = 4;
                    if (assigned >= need) continue;
                    float score = fd + float(assigned) * 140.0f;
                    if (score < bestFacScore) {
                        bestFacScore = score;
                        bestFac = &f;
                    }
                }
                if (bestFac) {
                    best = bestFac;
                    bestD = bestFacScore;
                }
            }
            if (isNano && !best) {
                for (const UnitInfo& o : ownUnits) {
                    if (o.id == u.id || !o.beingBuilt) continue;
                    auto od = defs.find(o.def);
                    if (od == defs.end() || od->second.speed > 1.0f) continue;
                    float d = dist2D(u.x, u.z, o.x, o.z);
                    if (supportRange > 0.0f && d > supportRange * 0.95f) continue;
                    if (o.def == nukeDef || o.def == antinukeDef || o.def == gantDef ||
                        o.def == lrpcDef || o.def == advFactoryDef || o.def == fusionDef)
                        d -= 260.0f;
                    if (d < bestD) { bestD = d; best = &o; }
                }
                if (!best) {
                    // No unfinished construction in range: repair damaged
                    // nearby assets, prioritizing critical structures and
                    // heavily damaged targets.
                    for (const UnitInfo& o : ownUnits) {
                        if (o.id == u.id || o.beingBuilt) continue;
                        if (o.maxHealth <= 0.0f || o.health >= o.maxHealth * 0.90f)
                            continue;
                        float d = dist2D(u.x, u.z, o.x, o.z);
                        if (supportRange > 0.0f && d > supportRange * 0.95f) continue;
                        float hpFrac = std::clamp(o.health / o.maxHealth, 0.0f, 1.0f);
                        d -= (1.0f - hpFrac) * 420.0f;
                        if (o.isFactory) d -= 160.0f;
                        if (o.def == shieldDef || o.def == antinukeDef ||
                            o.def == nukeDef || o.def == lrpcDef)
                            d -= 260.0f;
                        if (o.def == fusionDef || o.def == advancedFusionDef)
                            d -= 180.0f;
                        if (d < bestD) { bestD = d; best = &o; nanoRepair = true; }
                    }
                }
            }
            if (!best) {
                for (const UnitInfo& f : ownUnits) {
                    if (!f.isFactory || f.beingBuilt) continue;
                    float d = dist2D(u.x, u.z, f.x, f.z);
                    if (immobileSupport && supportRange > 0.0f && d > supportRange * 0.95f) continue;
                    if (d < bestD) { bestD = d; best = &f; }
                }
            }
            if (!best && isBase) {
                // Immobile pad: if no factory is in reach, assist nearby
                // construction/repair work instead of pointing at a far factory.
                for (const UnitInfo& o : ownUnits) {
                    if (o.id == u.id) continue;
                    if (!o.beingBuilt && (o.maxHealth <= 0.0f || o.health >= o.maxHealth * 0.97f))
                        continue;
                    float d = dist2D(u.x, u.z, o.x, o.z);
                    if (supportRange > 0.0f && d > supportRange * 0.9f) continue;
                    if (d < bestD) { bestD = d; best = &o; }
                }
            }
            if (!best && !isNano && commanderId >= 0) {
                for (const UnitInfo& c : ownUnits) {
                    if (c.id == commanderId) { best = &c; break; }
                }
            }
            if (!best) continue;
            int targetId = best->id;
            int curGuard = -1;
            auto git = nanoGuardByUnit.find(u.id);
            if (git != nanoGuardByUnit.end()) curGuard = git->second;
            else curGuard = currentGuardTarget(u.id);
            // Leave a unit alone when it is busy with some non-guard order
            // (e.g. repairing/building). Only re-order idle units or units
            // whose current order is a guard.
            if (u.commands > 0 && curGuard < 0) continue;
            if (nanoRepair) {
                if (issueRepair(u.id, targetId)) {
                    if (frame - lastNanoRepairLogFrame >= 300) {
                        lastNanoRepairLogFrame = frame;
                        char nrbuf[190];
                        std::snprintf(nrbuf, sizeof(nrbuf),
                                      "nano repair: %s#%d -> %s#%d hp=%.0f%%",
                                      defName(u.def).c_str(), u.id,
                                      defName(best->def).c_str(), best->id,
                                      100.0f * best->health / std::max(1.0f, best->maxHealth));
                        log(nrbuf);
                    }
                    continue;
                }
            }
            if (guardTargetsUnit(u.id, targetId)) continue;
            issueGuard(u.id, targetId);
        }
    }

    float unitTrackFactor(int defId) const {
        auto ex = unitCombatExposure.find(defId);
        auto lo = unitCombatLoss.find(defId);
        if (ex == unitCombatExposure.end() || ex->second < 1.0f) return 1.0f;
        float loss = (lo == unitCombatLoss.end()) ? 0.0f : lo->second;
        float ratio = loss / std::max(1.0f, ex->second);
        return std::clamp(1.10f - 0.35f * ratio, 0.78f, 1.12f);
    }

    float unitCombatWorth(const DefInfo& d) const {
        if (!d.canAttack || d.isBuilder) return 0.0f;
        float hp = std::max(1.0f, d.health);
        float dps = d.dps;
        if (dps <= 0.01f && !d.antiAirOnly)
            dps = std::max(1.0f, d.costMetal * 0.35f);
        if (dps <= 0.01f) dps = std::max(1.0f, d.costMetal * 0.25f);
        float range = std::max(80.0f, d.weaponRange > 0.0f ? d.weaponRange : 220.0f);
        float rangeFactor = 1.0f + 0.32f * std::min(1.0f, range / 1100.0f);
        float aoeFactor = 1.0f + 0.25f * std::min(1.0f, d.aoe / 128.0f);
        return std::sqrt(hp * dps) * rangeFactor * aoeFactor;
    }

    void updateStrategyProfile() {
        int eco = 0, staticDefs = 0, enemyAirMass = 0;
        bool tech = false;
        float visibleMix[16] = {0.0f};
        std::unordered_set<int> visIds;
        for (const EnemyInfo& e : enemies) visIds.insert(e.id);
        for (const EnemyInfo& e : enemies) {
            if (e.isEconomy) eco++;
            int r = std::clamp(int(e.role), 0, 15);
            // Production counter-mix tracks enemy combat roles only; economy
            // and support structures would otherwise dilute the shares.
            if (!e.isEconomy && !e.isConstructor && !e.isExtractor &&
                r != int(UnitRole::Other) && r != int(UnitRole::Support) &&
                r != int(UnitRole::Scout))
                visibleMix[r] += std::max(10.0f, e.power) *
                                 (e.radarOnly ? 0.5f : 1.0f);
            if (!e.isAir && !e.isConstructor && !e.isEconomy &&
                !ownUnitGrid.empty()) {
                gridScratch.clear();
                ownUnitGrid.query(e.x, e.z, 1000.0f, gridScratch);
                bool nearOwn = false;
                for (int idx : gridScratch) {
                    if (idx < 0 || idx >= int(ownUnits.size())) continue;
                    const UnitInfo& u = ownUnits[idx];
                    if (!u.beingBuilt && (u.isFactory || u.isExtractor ||
                                          u.isDefense || u.isEnergy)) {
                        if (dist2D(u.x, u.z, e.x, e.z) < 1000.0f) {
                            nearOwn = true; break;
                        }
                    }
                }
                if (nearOwn) noteAttackOrigin(e.x, e.z, 0.5f);
            }
            auto dit = defs.find(e.def);
            if (dit == defs.end()) continue;
            const DefInfo& d = dit->second;
            if (d.speed <= 1.0f && d.canAttack) staticDefs++;
            if (e.isAir) enemyAirMass++;
            if (!e.isEconomy && d.costMetal >= 350.0f && e.role != UnitRole::Other)
                tech = true;
            if (d.costMetal >= 450.0f && d.canAttack) tech = true;
        }
        // Remembered mobile groups not currently visible still inform role
        // mix, eco-heavy pressure and air mass for a short decay window.
        for (const MobileMemory& m : enemyMobileMemory) {
            if (visIds.count(m.id)) continue;
            int age = frame - m.frame;
            if (age < 0 || age > 1800) continue;
            float decay = 1.0f - float(age) / 1800.0f;
            if (m.isEconomy || m.isConstructor || m.isExtractor) eco++;
            int r = std::clamp(int(m.role), 0, 15);
            if (!m.isEconomy && !m.isConstructor && !m.isExtractor &&
                r != int(UnitRole::Other) && r != int(UnitRole::Support) &&
                r != int(UnitRole::Scout))
                visibleMix[r] += std::max(10.0f, m.power) * 0.5f * decay;
            auto dit = defs.find(m.defId);
            if (dit != defs.end()) {
                if (m.isAir) enemyAirMass++;
                if (!m.isEconomy && dit->second.costMetal >= 350.0f &&
                    m.role != UnitRole::Other)
                    tech = true;
                if (dit->second.costMetal >= 450.0f && dit->second.canAttack)
                    tech = true;
            }
        }
        // A mass enemy air force counts as credible tech pressure: pull the
        // T2 lab emergency gate forward so air plants and AA tiers arrive
        // before the normal 6:30 transition.
        // Remembered enemy structures continue to signal economy emphasis
        // for a decayed window even after they leave vision.
        for (const EnemyStructureMemory& m : enemyStructureMemory) {
            int age = frame - m.frame;
            if (age < 0 || age > 2400) continue;
            auto dit = defs.find(m.defId);
            if (dit == defs.end()) continue;
            const DefInfo& d = dit->second;
            if ((d.extractsMetal > 0.0f || contains(d.lowerName, "mex") ||
                 d.converterCapacity > 0.5f ||
                 d.energyMake > 5.0f || contains(d.lowerName, "fus")) &&
                age < 1200)
                eco++;
        }
        enemyTechSeen = tech || enemyAirMass >= 4;
        enemyEcoHeavy = (eco >= 5);
        enemyTurtle = (staticDefs >= 4);
        strategyMode = enemyTechSeen ? 2 : (enemyTurtle ? 3 : (enemyEcoHeavy ? 1 : 0));

        // Decayed enemy role composition, about 20-30 s half-life, so the
        // production counter-mix keeps answering what was just seen instead of
        // forgetting the moment those units leave vision.
        const float keep = 0.97f;
        float total = 0.0f;
        for (int r = 0; r < 16; ++r) {
            enemyRoleMemory[r] = enemyRoleMemory[r] * keep +
                                 visibleMix[r] * (1.0f - keep);
            if (enemyRoleMemory[r] < 0.05f) enemyRoleMemory[r] = 0.0f;
            total += enemyRoleMemory[r];
        }
        if (frame > 0 && frame % 2700 == 0 && total > 1.0f) {
            static const char* roleNames[16] = {
                "other", "raider", "assault", "skirmish", "riot", "artillery",
                "bomber", "heavy", "antiair", "support", "scout", "", "", "", "", ""
            };
            std::string out = "enemy memory:";
            for (int r = 0; r < 11; ++r) {
                if (enemyRoleMemory[r] < total * 0.02f) continue;
                char part[40];
                std::snprintf(part, sizeof(part), " %s=%.0f%%",
                              roleNames[r], 100.0f * enemyRoleMemory[r] / total);
                out += part;
            }
            if (out != "enemy memory:") log(out);
        }
        if (frame - lastIntelLogFrame >= 900) {
            lastIntelLogFrame = frame;
            char imb[190];
            std::snprintf(imb, sizeof(imb),
                          "intel memory: groups=%d visible=%zu airMem=%d arrival=%.0f tech=%d eco=%d",
                          int(enemyMobileMemory.size()), enemies.size(),
                          rememberedEnemyAirCount(),
                          enemyArrivalTimeAt(home[0], home[2]),
                          int(enemyTechSeen), int(enemyEcoHeavy));
            log(imb);
        }
        if (frame - lastEnemyEconLogFrame >= 900) {
            lastEnemyEconLogFrame = frame;
            int eMex = 0, eUp = 0, eConv = 0, eFus = 0, eBuilders = 0;
            float t1Extract = 0.0f;
            if (mexDef >= 0) {
                auto tdit = defs.find(mexDef);
                if (tdit != defs.end()) t1Extract = tdit->second.extractsMetal;
            }
            auto countEcoDef = [&](int defId, int& mex, int& up, int& conv, int& fus) {
                auto dit = defs.find(defId);
                if (dit == defs.end()) return;
                const DefInfo& d = dit->second;
                const std::string& ln = d.lowerName;
                bool isMex = d.extractsMetal > 0.0f || contains(ln, "mex") ||
                             contains(ln, "moho");
                if (isMex) {
                    mex++;
                    bool upgraded = (advMexDef >= 0 && defId == advMexDef) ||
                                    contains(ln, "moho") ||
                                    (d.extractsMetal > 0.0f && t1Extract > 0.0f &&
                                     d.extractsMetal > t1Extract * 1.5f);
                    if (upgraded) up++;
                }
                if (d.converterCapacity > 0.5f) conv++;
                if (contains(ln, "fus")) fus++;
            };
            std::unordered_set<int> visibleEnemyIds;
            for (const EnemyInfo& e : enemies) {
                visibleEnemyIds.insert(e.id);
                countEcoDef(e.def, eMex, eUp, eConv, eFus);
                if (e.isConstructor) eBuilders++;
            }
            for (const EnemyStructureMemory& m : enemyStructureMemory) {
                if (frame - m.frame > 2400) continue;
                if (visibleEnemyIds.count(m.id)) continue;
                countEcoDef(m.defId, eMex, eUp, eConv, eFus);
            }
            for (const MobileMemory& m : enemyMobileMemory) {
                if (frame - m.frame > 1800) continue;
                if (m.isConstructor && !visibleEnemyIds.count(m.id)) eBuilders++;
            }
            float estIncome = float(eMex - eUp) * 1.0f + float(eUp) * 3.2f +
                              float(eConv) * 1.2f + float(eFus) * 12.0f;
            char eebuf[210];
            std::snprintf(eebuf, sizeof(eebuf),
                          "enemy economy: mex=%d upgraded=%d conv=%d fusion=%d builders=%d estIncome=%.0f",
                          eMex, eUp, eConv, eFus, eBuilders, estIncome);
            log(eebuf);
        }
        if (frame - lastStrategyLogFrame >= 900) {
            lastStrategyLogFrame = frame;
            char stbuf[170];
            std::snprintf(stbuf, sizeof(stbuf),
                          "strategy: mode=%d tech=%d ecoHeavy=%d turtle=%d mapPressure=%.2f",
                          strategyMode, int(enemyTechSeen), int(enemyEcoHeavy),
                          int(enemyTurtle), mapSharePressure);
            log(stbuf);
        }
    }

    // Coarse land-grid corridor search used when the direct line crosses water
    // or map void: BFS on landReach and return a nearby reachable waypoint.
    bool findLandCorridorWaypoint(float fromX, float fromZ, float toX, float toZ,
                                  float& ox, float& oz) {
        if (landReach.empty() || landStep <= 0.0f) return false;
        if (!pathCrossesWater(fromX, fromZ, toX, toZ)) return false;
        int sx = std::clamp(int(fromX / landStep), 0, landCols - 1);
        int sz = std::clamp(int(fromZ / landStep), 0, landRows - 1);
        int tx = std::clamp(int(toX / landStep), 0, landCols - 1);
        int tz = std::clamp(int(toZ / landStep), 0, landRows - 1);
        int start = sz * landCols + sx;
        if (!landReach[size_t(start)]) {
            // Snap start to nearest reachable cell.
            bool found = false;
            for (int dz = -2; dz <= 2 && !found; ++dz)
                for (int dx = -2; dx <= 2 && !found; ++dx) {
                    int cx = sx + dx, cz = sz + dz;
                    if (cx < 0 || cz < 0 || cx >= landCols || cz >= landRows) continue;
                    int ci = cz * landCols + cx;
                    if (landReach[size_t(ci)]) { start = ci; found = true; }
                }
            if (!found) return false;
        }
        int targetCell = -1;
        for (int ring = 0; ring <= 4 && targetCell < 0; ++ring) {
            for (int dz = -ring; dz <= ring && targetCell < 0; ++dz)
                for (int dx = -ring; dx <= ring; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dz)) != ring) continue;
                    int cx = tx + dx, cz = tz + dz;
                    if (cx < 0 || cz < 0 || cx >= landCols || cz >= landRows) continue;
                    int ci = cz * landCols + cx;
                    if (landReach[size_t(ci)]) { targetCell = ci; break; }
                }
        }
        if (targetCell < 0 || start == targetCell) return false;
        uint64_t cacheKey = (uint64_t(uint32_t(start)) << 32) | uint32_t(targetCell);
        auto cit = corridorCache.find(cacheKey);
        if (cit != corridorCache.end() &&
            frame - cit->second.frame <= 60 && frame >= cit->second.frame) {
            if (!cit->second.found) return false;
            ox = cit->second.x; oz = cit->second.z;
            return true;
        }
        if (corridorParent.size() != landReach.size()) {
            corridorParent.assign(landReach.size(), -1);
            corridorSeen.assign(landReach.size(), 0);
            corridorGeneration = 0;
        }
        corridorGeneration++;
        if (corridorGeneration == 0) {
            std::fill(corridorSeen.begin(), corridorSeen.end(), 0);
            corridorGeneration = 1;
        }
        uint32_t gen = corridorGeneration;
        corridorQueue.clear();
        corridorQueue.push_back(start);
        corridorSeen[size_t(start)] = gen;
        corridorParent[size_t(start)] = start;
        const int dxs[4] = {1, -1, 0, 0};
        const int dzs[4] = {0, 0, 1, -1};
        bool reached = false;
        for (size_t head = 0; head < corridorQueue.size() && !reached; ++head) {
            int cur = corridorQueue[head];
            int cx = cur % landCols, cz = cur / landCols;
            for (int k = 0; k < 4; ++k) {
                int nx = cx + dxs[k], nz = cz + dzs[k];
                if (nx < 0 || nz < 0 || nx >= landCols || nz >= landRows) continue;
                int ni = nz * landCols + nx;
                if (corridorSeen[size_t(ni)] == gen || !landReach[size_t(ni)]) continue;
                corridorSeen[size_t(ni)] = gen;
                corridorParent[size_t(ni)] = cur;
                if (ni == targetCell) { reached = true; break; }
                corridorQueue.push_back(ni);
            }
        }
        bool found = false;
        float outX = 0.0f, outZ = 0.0f;
        if (reached) {
            std::vector<int> path;
            path.reserve(64);
            for (int c = targetCell; c != start; c = corridorParent[size_t(c)]) {
                path.push_back(c);
                if (c < 0 || int(path.size()) > landCols * landRows) break;
            }
            if (!path.empty()) {
                int idx = std::max(0, int(path.size()) - 7);
                int c = path[size_t(idx)];
                float wx = (float(c % landCols) + 0.5f) * landStep;
                float wz = (float(c / landCols) + 0.5f) * landStep;
                if (isUnitOpenGround(wx, wz, 80.0f, 50.0f)) {
                    outX = wx; outZ = wz;
                    found = true;
                }
            }
        }
        if (corridorCache.size() > 512) {
            for (auto it = corridorCache.begin(); it != corridorCache.end();) {
                if (frame - it->second.frame > 120) it = corridorCache.erase(it);
                else ++it;
            }
            if (corridorCache.size() > 512) corridorCache.clear();
        }
        corridorCache[cacheKey] = CorridorCacheEntry{outX, outZ, found, frame};
        if (!found) return false;
        ox = outX; oz = outZ;
        return true;
    }

    void runFactories(int nFactory, int nConstructors, float mIncome) {
        (void)nFactory;
        (void)nConstructors;
        int nAdvFactoryOwned = 0;
        if (advFactoryDef >= 0) {
            for (const UnitInfo& x : ownUnits)
                if (x.def == advFactoryDef && !x.beingBuilt) nAdvFactoryOwned++;
        }
        int enemyAir = countEnemyAir();
        int enemyAirNear = countEnemyAirNear(home[0], home[2], 3200.0f);
        int enemyAirMem = rememberedEnemyAirCount();
        bool enemyAirKnown = enemyAir > 0 || enemyAirNear > 0 || enemyAirMem > 0;
        float eCurNow = (cb->Economy_getCurrent && energyId >= 0)
                            ? cb->Economy_getCurrent(aiId, energyId) : 0.0f;
        float eIncNow = (cb->Economy_getIncome && energyId >= 0)
                            ? cb->Economy_getIncome(aiId, energyId) : 0.0f;
        float eUseNow = (cb->Economy_getUsage && energyId >= 0)
                            ? cb->Economy_getUsage(aiId, energyId) : 0.0f;
        float eStoreNow = (cb->Economy_getStorage && energyId >= 0)
                              ? cb->Economy_getStorage(aiId, energyId) : 0.0f;
        bool powerStalled = (eIncNow + 2.0f < eUseNow) ||
                            (eStoreNow > 0.0f && eCurNow < eStoreNow * 0.10f);
        // Enemy composition counts for production response.
        int enemyHeavy = 0, enemyArtillery = 0;
        float enemyCombatNearValue = 0.0f;
        float enemyGroundNearPower = 0.0f;
        for (const EnemyInfo& e : enemies) {
            if (e.role == UnitRole::Heavy) enemyHeavy++;
            if (e.role == UnitRole::Artillery) enemyArtillery++;
            if (dist2D(e.x, e.z, home[0], home[2]) < 3500.0f) {
                if (!e.isConstructor && !e.isExtractor)
                    enemyCombatNearValue += std::max(0.0f, e.power);
                if (!e.isAir && !e.isConstructor && !e.isExtractor)
                    enemyGroundNearPower += std::max(0.0f, e.power);
            }
        }
        // Standing base defenses already handle small raiders; do not let a
        // lone scout clear the production queue or force a huge home garrison.
        float homeStaticDefenseValue = 0.0f;
        for (const UnitInfo& d : ownUnits) {
            if (d.beingBuilt) continue;
            bool towerDef = (d.def == defenseDef || d.def == heavyDefenseDef ||
                             d.def == eliteDefenseDef || d.def == aaDef ||
                             d.def == heavyAADef || d.def == eliteAADef);
            if (!towerDef) continue;
            if (dist2D(d.x, d.z, home[0], home[2]) > 3500.0f) continue;
            auto dit = defs.find(d.def);
            if (dit != defs.end())
                homeStaticDefenseValue += std::min(300.0f, std::max(0.0f, dit->second.costMetal));
        }
        bool staticCoversRaid = enemyGroundNearPower > 0.0f &&
            homeStaticDefenseValue >= std::max(140.0f, enemyGroundNearPower * 2.5f);
        bool basePushThreat = enemyGroundNearPower >= 200.0f && !staticCoversRaid;
        float mCurPause = (cb->Economy_getCurrent && metalId >= 0)
                              ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
        float mStorePause = (cb->Economy_getStorage && metalId >= 0)
                                ? cb->Economy_getStorage(aiId, metalId) : 0.0f;
        bool heavyProjectPending = false;
        for (const Pending& q : pending) {
            if (q.kind == 13 || q.kind == 22 || q.kind == 8 ||
                q.kind == 19 || q.kind == 18) {
                heavyProjectPending = true; break;
            }
        }
        if (!heavyProjectPending) heavyPauseStartFrame = -100000;
        float pauseFloor = std::max(160.0f, mStorePause * 0.08f);
        bool heavyProjectStalling = heavyProjectPending && !basePushThreat &&
                                    mCurPause < pauseFloor;
        if (heavyProjectStalling && heavyPauseStartFrame < 0)
            heavyPauseStartFrame = frame;
        if (heavyProjectStalling && frame - heavyPauseStartFrame > 3600) {
            // Resume army production after the two minute batch window even
            // if the project is still slowly completing.
            heavyProjectStalling = false;
        }

        float enemyGroundClosePower = 0.0f;
        int enemyGroundCloseCount = 0;
        for (const EnemyInfo& e : enemies) {
            if (e.isAir || e.isConstructor || e.isExtractor) continue;
            if (dist2D(e.x, e.z, home[0], home[2]) < 1500.0f) {
                enemyGroundClosePower += std::max(0.0f, e.power);
                enemyGroundCloseCount++;
            }
        }
        // Cap standing army metal value. Without this, many T1 factories
        // continuously spam cheap T1 units (huge unit counts, CPU lag) and
        // consume metal that should fund T2 labs/constructors/economy.
        float armyValue = 0.0f;
        float homeCombatValue = 0.0f;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || !u.isCombat || u.isMobileBuilder) continue;
            auto dit = defs.find(u.def);
            if (dit != defs.end()) {
                float mcost = std::max(0.0f, dit->second.costMetal);
                armyValue += mcost;
                if (dist2D(u.x, u.z, home[0], home[2]) < 3000.0f)
                    homeCombatValue += mcost;
            }
        }
        // Include already queued/in-production combat units so many factories
        // do not all overshoot the cap in the same tick.
        int queuedCombatCount = 0;
        if (cb->Unit_getCurrentCommands && cb->Unit_CurrentCommand_getId) {
            for (const UnitInfo& f : ownUnits) {
                if (!f.isFactory || f.beingBuilt) continue;
                int ncmd = std::min(8, cb->Unit_getCurrentCommands(aiId, f.id));
                for (int ci = 0; ci < ncmd; ++ci) {
                    int cid = cb->Unit_CurrentCommand_getId(aiId, f.id, ci);
                    if (cid >= 0) continue;
                    auto ud = defs.find(-cid);
                    if (ud == defs.end()) continue;
                    const DefInfo& d = ud->second;
                    if (!d.isBuilder && d.canAttack && d.speed > 0.0f) {
                        armyValue += std::max(0.0f, d.costMetal);
                        queuedCombatCount++;
                    }
                }
            }
        }
        float enemyCombatValue = 0.0f;
        for (const EnemyInfo& e : enemies) {
            if (e.isConstructor || e.isExtractor) continue;
            enemyCombatValue += std::max(0.0f, e.power);
        }
        // Remember which enemy combat definitions have been fielded so the
        // factory counter-mix prices candidates against the actual matchups
        // (per-metal square law), not only broad role categories.
        std::vector<std::pair<int, float>> enemyDefMix;
        {
            std::unordered_map<int, float> mixW;
            std::unordered_set<int> seenDefIds;
            for (const EnemyInfo& e : enemies) {
                if (e.def < 0) continue;
                auto dit = defs.find(e.def);
                if (dit == defs.end()) continue;
                const DefInfo& d = dit->second;
                if (!d.canAttack || e.isConstructor || e.isExtractor) continue;
                float w = std::max(10.0f, e.power) * (e.radarOnly ? 0.5f : 1.0f);
                if (d.speed <= 1.0f && !e.isAir) w *= 0.35f;
                mixW[e.def] += w;
                seenDefIds.insert(e.def);
            }
            for (const MobileMemory& m : enemyMobileMemory) {
                int age = frame - m.frame;
                if (age < 0 || age > 1800) continue;
                if (seenDefIds.count(m.defId)) continue;
                auto dit = defs.find(m.defId);
                if (dit == defs.end()) continue;
                const DefInfo& d = dit->second;
                if (!d.canAttack || d.isBuilder) continue;
                float w = std::max(10.0f, m.power) *
                          (1.0f - float(age) / 1800.0f) * 0.5f;
                if (w > 0.0f) mixW[m.defId] += w;
            }
            enemyDefMix.reserve(mixW.size());
            for (const auto& kv : mixW) enemyDefMix.push_back(kv);
        }
        float mCur = (cb->Economy_getCurrent && metalId >= 0)
                         ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
        float mStore = (cb->Economy_getStorage && metalId >= 0)
                           ? cb->Economy_getStorage(aiId, metalId) : 0.0f;
        float storageFrac = (mStore > 100.0f) ? std::clamp(mCur / mStore, 0.0f, 1.0f) : 0.0f;
        float navyValue = 0.0f;
        int navyShips = 0;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || !u.isCombat) continue;
            if (!isWaterOnlyDef(u.def)) continue;
            auto dit = defs.find(u.def);
            if (dit == defs.end()) continue;
            navyValue += std::max(0.0f, dit->second.costMetal);
            navyShips++;
        }
        float enemyNavyPower = 0.0f;
        for (const EnemyInfo& e : enemies) {
            if (e.isAir) continue;
            bool waterEnemy = isWaterOnlyDef(e.def) || enemyIsOnWater(e);
            if (waterEnemy) enemyNavyPower += std::max(0.0f, e.power) * 0.5f;
        }
        float navyValueTarget = std::max(800.0f, mIncome * 18.0f + enemyNavyPower);
        float airValue = 0.0f;
        int airCount = 0;
        float enemyAirPower = 0.0f;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || !u.isCombat) continue;
            auto dit = defs.find(u.def);
            if (dit == defs.end() || !dit->second.isAir) continue;
            airValue += std::max(0.0f, dit->second.costMetal);
            airCount++;
        }
        for (const EnemyInfo& e : enemies)
            if (e.isAir) enemyAirPower += std::max(10.0f, e.power) * 0.5f;
        float airValueTarget = std::max(enemyAirKnown ? 700.0f : 450.0f,
                                        mIncome * (enemyAirKnown ? 16.0f : 8.0f) +
                                            enemyAirPower);
        if (frame - lastAirBuildLogFrame >= 600 && !ownUnits.empty()) {
            bool haveAirFactory = false;
            for (const UnitInfo& u : ownUnits)
                if (u.def == airFactoryDef || u.def == advAirFactoryDef)
                    haveAirFactory = true;
            if (haveAirFactory) {
                lastAirBuildLogFrame = frame;
                char afbuf[170];
                std::snprintf(afbuf, sizeof(afbuf),
                              "air build: wing=%.0f/%.0f aircraft=%d income=%.0f",
                              airValue, airValueTarget, airCount, mIncome);
                log(afbuf);
            }
        }
        if (frame - lastNavalBuildLogFrame >= 600 && !ownUnits.empty()) {
            bool haveNavyFactory = false;
            for (const UnitInfo& u : ownUnits)
                if (u.def == navalFactoryDef || u.def == hoverFactoryDef)
                    haveNavyFactory = true;
            if (haveNavyFactory) {
                lastNavalBuildLogFrame = frame;
                char nfbuf[170];
                std::snprintf(nfbuf, sizeof(nfbuf),
                              "naval build: fleet=%.0f/%.0f ships=%d income=%.0f",
                              navyValue, navyValueTarget, navyShips, mIncome);
                log(nfbuf);
            }
        }
        float armyValueTarget = (std::max(1200.0f, mIncome * 42.0f) +
                                 std::min(10000.0f, enemyCombatValue * 0.85f)) *
                                spendProfile.armyNeed;
        if (basePushThreat) {
            armyValueTarget *= 1.45f;
            // Extra home-defence allowance when a remote field army makes the
            // global cap look satisfied while the base itself has no cover.
            armyValueTarget += std::max(900.0f, enemyCombatNearValue * 1.25f) +
                               std::max(0.0f, enemyCombatNearValue * 0.8f - homeCombatValue);
        }
        if (storageFrac > 0.55f)
            armyValueTarget *= 1.0f + std::min(0.6f, (storageFrac - 0.55f) * 1.6f);
        // Never float a full bank while factories sit idle: keep a hard
        // ceiling so unit counts stay bounded for CPU, but let advanced
        // factories carry the bulk of the value.
        armyValueTarget = std::min(armyValueTarget, 32000.0f);

        int liveCombat = 0;
        for (const UnitInfo& u : ownUnits) {
            if (!u.beingBuilt && u.isCombat && !u.isMobileBuilder) liveCombat++;
        }
        int landLabs = 0;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            if (u.def == factoryDef || u.def == advFactoryDef) landLabs++;
        }
        // Garrison floor: keep at least one real combat unit per land factory
        // in the field/queue before allowing more constructors. Combined with
        // the early order rhythm this prevents an all-constructor opening
        // while still letting the first raider and constructor alternate.
        int garrisonFloor = std::max(1, landLabs);
        if (enemyCombatValue > 0.0f) garrisonFloor += 1;
        if (basePushThreat) garrisonFloor += 8;

        // Constructor swarm scaling, modelled on the observed opponent
        // economy: continuous cheap builder production from every factory is
        // the primary multiplier for expansion, nanite build power, power,
        // reclaim and late-game projects. The old per-type caps (12 T1 land /
        // 7 T2 land / 1 air / 1 resurrect) plateaued around ~20 workers while
        // the opponent fielded 60-66 live constructors by minute 17.
        int totalBuilders = 0;
        int nonComBuilders = 0;
        for (const UnitInfo& x : ownUnits) {
            if (x.beingBuilt) continue;
            if (isConstructionUnit(x)) {
                totalBuilders++;
                nonComBuilders++;
                continue;
            }
            if (x.isMobileBuilder && isCommanderDef(x.def)) totalBuilders++;
        }
        // Count constructors already queued/in production in factories.
        if (cb->Unit_getCurrentCommands && cb->Unit_CurrentCommand_getId) {
            for (const UnitInfo& f : ownUnits) {
                if (!f.isFactory || f.beingBuilt) continue;
                int ncmd = std::min(8, cb->Unit_getCurrentCommands(aiId, f.id));
                for (int ci = 0; ci < ncmd; ++ci) {
                    int cid = cb->Unit_CurrentCommand_getId(aiId, f.id, ci);
                    if (cid < 0 && isRealConstructorDef(-cid)) {
                        totalBuilders++;
                        nonComBuilders++;
                    }
                }
            }
        }
        // Builder demand combines the income curve with real work backlog:
        // active sites, open extractor spots and future expansion room. Idle
        // constructor swarms stop once the base has enough hands for its work.
        int activeSites = int(pending.size());
        int openSpots = int(metalSpotsByHome.size());
        for (const UnitInfo& x : ownUnits) if (x.isExtractor) --openSpots;
        for (const Pending& p : pending) if (p.kind == 0) --openSpots;
        openSpots = std::max(0, openSpots);
        int incomeTarget = int(std::round(
            (3.0f + std::max(0.0f, mIncome) / 3.0f + float(frame) / 1200.0f) *
            spendProfile.builderNeed));
        int ownedMex = std::max(0, int(metalSpotsByHome.size()) - openSpots);
        int upgradableMexNow = 0;
        for (const UnitInfo& x : ownUnits) {
            if (x.beingBuilt) continue;
            if (x.isExtractor && x.def != advMexDef) upgradableMexNow++;
        }
        bool haveT2Builder = false;
        for (const UnitInfo& x : ownUnits) {
            if (!x.beingBuilt && isRealConstructorDef(x.def) && x.def != factoryDef &&
                canBuilderBuild(x.def, advMexDef >= 0 ? advMexDef : mexDef)) {
                haveT2Builder = true; break;
            }
        }
        int upgradeHands = haveT2Builder ? upgradableMexNow : 0;
        int workloadTarget = 8 + activeSites * 2 + std::min(30, openSpots / 2) +
                             std::min(32, int(std::max(0.0f, mIncome) / 6.0f)) +
                             std::min(24, std::max(0, nFactory) * 4) +
                             std::min(16, ownedMex / 2) +
                             std::min(14, upgradeHands);
        workloadTarget = int(std::round(float(workloadTarget) *
                                        spendProfile.builderNeed));
        int spillHands = 0;
        if (nFactory >= 1) {
            float fill = (mStore > 100.0f)
                             ? std::clamp(mCur / mStore, 0.0f, 1.0f) : 0.0f;
            float spillRaw = std::max(0.0f, (fill - 0.55f) * 30.0f) +
                             std::max(0.0f, mCur - mStore * 0.35f) / 80.0f;
            spillHands = int(std::clamp(spillRaw, 0.0f, 25.0f));
        }
        int feedCap = std::max(6, int((std::max(0.0f, mIncome) * 4.0f +
                                       std::max(0.0f, mCur) * 0.10f + 40.0f) / 10.0f) +
                                  spillHands);
        int totalBuilderTarget = std::clamp(
            std::min(std::max(incomeTarget, 4) + spillHands, feedCap), 2, 64);
        if (frame - lastFactoryFloorLogFrame >= 600) {
            lastFactoryFloorLogFrame = frame;
            char ffbuf[230];
            std::snprintf(ffbuf, sizeof(ffbuf),
                          "factory floor: incomeTarget=%d workload=%d feedCap=%d spill=%d target=%d workers=%d openSpots=%d upgradeHands=%d",
                          incomeTarget, workloadTarget, feedCap, spillHands,
                          totalBuilderTarget, totalBuilders, openSpots, upgradeHands);
            log(ffbuf);
        }
        int projectedBuilders = totalBuilders;
        // Per-type caps only prevent every factory from making the same
        // constructor; the global target above is the real limit.
        CtorTargets ctorTargets = computeCtorTargets(totalBuilderTarget);
        int t1CtorTarget = ctorTargets.t1;
        int t2CtorTarget = ctorTargets.t2;
        int airCtorTarget = ctorTargets.air;
        int advAirCtorTarget = ctorTargets.advAir;
        std::unordered_map<int, int> ctorHave;
        std::unordered_map<int, int> tickOrderedDef;
        std::vector<float> tickRoleOrdered(16, 0.0f);
        auto haveBuilder = [&](int defId) -> int {
            auto it = ctorHave.find(defId);
            if (it != ctorHave.end()) return it->second;
            int c = 0;
            for (const UnitInfo& x : ownUnits) {
                if (x.def == defId) c++;
            }
            // Count a constructor that a factory already has in production
            // (its nanoframe is not always visible yet), plus orders issued
            // earlier in this same tick across other factory lines.
            int queuedNow = countFactoriesProducingDef(defId);
            c += queuedNow;
            // Sent-order ledger covers orders already issued but not visible
            // in engine queues yet; avoid double counting visible ones.
            c += std::max(0, countSentOrders(defId) - queuedNow);
            auto to = tickOrderedDef.find(defId);
            if (to != tickOrderedDef.end()) c += to->second;
            ctorHave[defId] = c;
            return c;
        };
        int rezHave = 0;
        if (resurrectDef >= 0) {
            for (const UnitInfo& x : ownUnits) if (x.def == resurrectDef) rezHave++;
            rezHave += countFactoriesProducingDef(resurrectDef);
        }
        int rezTarget = std::clamp(
            1 + int(std::max(0.0f, mIncome) / 120.0f), 1, 4);
        bool rezPlanned = false;

        std::vector<const UnitInfo*> factoryOrder;
        for (const UnitInfo& f : ownUnits) {
            if (f.isFactory && !f.beingBuilt) factoryOrder.push_back(&f);
        }
        auto factoryPriority = [&](int def) -> int {
            if (def == gantDef) return 0;
            if (def == advAirFactoryDef) return 1;
            if (def == advFactoryDef) return 2;
            if (def == airFactoryDef) return 3;
            if (def == factoryDef) return 4;
            return 5;
        };
        std::sort(factoryOrder.begin(), factoryOrder.end(), [&](const UnitInfo* a, const UnitInfo* b) {
            int pa = factoryPriority(a->def), pb = factoryPriority(b->def);
            if (pa != pb) return pa < pb;
            return a->id < b->id;
        });
        if (!factoryOrder.empty() && frame >= TICK_FRAMES &&
            frame - lastProductionTargetLogFrame >= 600) {
            lastProductionTargetLogFrame = frame;
            char ptbuf[240];
            std::snprintf(ptbuf, sizeof(ptbuf),
                          "production targets: builders=%d/%d t1ctor=%d t2ctor=%d airctor=%d advAirctor=%d armyValue=%.0f/%.0f buildNeed=%.2f armyNeed=%.2f",
                          totalBuilders, totalBuilderTarget, t1CtorTarget,
                          t2CtorTarget, airCtorTarget, advAirCtorTarget,
                          armyValue, armyValueTarget, spendProfile.builderNeed,
                          spendProfile.armyNeed);
            log(ptbuf);
        }
        for (const UnitInfo* fptr : factoryOrder) {
            const UnitInfo& u = *fptr;
            // Keep T1 fodder labs from bloating live unit counts once the
            // army/advanced lines already field a large force.
            if (u.def == factoryDef && liveCombat >= 180) continue;
            if (liveCombat >= 300) continue;
            int facCtor = -1;
            std::vector<int> facCombat;
            getFactoryPlan(u.def, facCtor, facCombat);

            // -2 = no scripted slot, -1 = constructor, >=0 = wanted UnitRole.
            int seqSlot = -2;
            // The scripted rhythms cover the opening only. Afterwards the
            // adaptive constructor/combat logic below takes over and prices
            // roles from enemy composition, army gaps and unit efficiency.
            if (u.def == factoryDef && facCtor >= 0 && t1LandOrderIndex < 39)
                seqSlot = Production::earlyLandOrderSlot(t1LandOrderIndex);
            else if (u.def == advFactoryDef && facCtor >= 0 && t2LandOrderIndex < 18)
                seqSlot = Production::midLandOrderSlot(t2LandOrderIndex);
            else if (u.def == airFactoryDef && (facCtor >= 0 || !facCombat.empty()) &&
                     airOrderIndex < 8)
                seqSlot = Production::airOrderSlot(airOrderIndex);

            // Count constructors already queued on this factory and remember
            // the head order: under base attack a constructor at the head is
            // cleared so defenders can be queued immediately.
            int factoryQueuedCtors = 0;
            int factoryQueuedCombat = 0;
            if (cb->Unit_getCurrentCommands && cb->Unit_CurrentCommand_getId) {
                int ncmd = std::min(8, cb->Unit_getCurrentCommands(aiId, u.id));
                for (int ci = 0; ci < ncmd; ++ci) {
                    int cid = cb->Unit_CurrentCommand_getId(aiId, u.id, ci);
                    if (cid < 0 && isRealConstructorDef(-cid)) factoryQueuedCtors++;
                    if (cid < 0 && !isRealConstructorDef(-cid)) {
                        auto od = defs.find(-cid);
                        if (od != defs.end() && od->second.canAttack &&
                            od->second.speed > 0.0f && !od->second.isBuilder)
                            factoryQueuedCombat++;
                    }
                }
            }
            int combatInField = liveCombat + queuedCombatCount;
            bool localDefenseUrgent = enemyGroundNearPower > 0.0f && !staticCoversRaid;
            bool landLab = (u.def == factoryDef || u.def == advFactoryDef);
            if (heavyProjectStalling && !localDefenseUrgent &&
                !basePushThreat && landLab) {
                if (u.commands > 0) issueStop(u.id);
                if (frame - lastBatchPauseLogFrame >= 600) {
                    lastBatchPauseLogFrame = frame;
                    char bpbuf[190];
                    std::snprintf(bpbuf, sizeof(bpbuf),
                                  "batch pause: stopping %s factory for heavy project (bank=%.0f)",
                                  defName(u.def).c_str(), mCurPause);
                    log(bpbuf);
                }
                continue;
            }
            // Only a severe, close multi-unit push cancels a queued T1 lab
            // constructor; clearing the queue every few seconds during a
            // small raid destroyed production progress and repeatedly
            // restarted constructors. Never cancel defenders queued behind it
            // and give the emergency stop a longer cooldown.
            // Queue depth shrinks under base pressure so stale orders do not
            // bury the next defenders behind a long production queue.
            int maxQueue = (u.def == airFactoryDef || u.def == advAirFactoryDef) ? 10 : 8;
            // Keep a rolling order window fed ahead of the factory so a line
            // never idles between elections while there is useful demand.
            if (mIncome >= 60.0f) maxQueue++;
            if (mIncome >= 120.0f) maxQueue++;
            if (mIncome >= 240.0f) maxQueue++;
            maxQueue = std::min(maxQueue, 14);
            if (basePushThreat && landLab) maxQueue = std::min(maxQueue, 4);
            if (u.commands >= maxQueue) continue;

            int toBuild = -1;
            if (facCtor >= 0 && u.commands < maxQueue) {
                int target = t1CtorTarget;
                if (u.def == advFactoryDef) target = t2CtorTarget;
                else if (u.def == navalFactoryDef) target = 2;
                else if (u.def == hoverFactoryDef) target = 2;
                else if (u.def == gantDef) target = 1;
                else if (u.def == airFactoryDef) target = airCtorTarget;
                else if (u.def == advAirFactoryDef) target = advAirCtorTarget;
                else target = t1CtorTarget;
                int have = haveBuilder(facCtor);
                bool specialWaterCtor = (u.def == hoverFactoryDef && have < target);
                // Keep a minimum real army before allowing more constructors;
                // always allow the very first builder if the base has none.
                bool garrisonOk = combatInField >= garrisonFloor ||
                                  (nConstructors == 0 && !localDefenseUrgent);
                bool queueSlotOk = factoryQueuedCtors < 3;
                int maxBuildersByArmy = 12 + combatInField * 2 +
                    int(std::min(60.0f, std::max(0.0f, mIncome) * 0.25f));
                bool armyRatioOk = nonComBuilders < maxBuildersByArmy;
                bool targetOk = (projectedBuilders < totalBuilderTarget && have < target) ||
                                (specialWaterCtor && !localDefenseUrgent);
                // Local raids are answered by mobile/static defenders; only
                // a real close base push pauses constructor production.
                bool ctorAllowed = !basePushThreat && garrisonOk &&
                                   armyRatioOk && targetOk;
                float armyFill = armyValue / std::max(1.0f, armyValueTarget);
                bool armyUrgent = localDefenseUrgent ||
                    combatInField < garrisonFloor ||
                    (spendProfile.army > spendProfile.buildPower * 1.25f &&
                     armyFill < 0.82f) ||
                    (storageFrac > 0.78f && armyFill < 0.90f);
                // Scripted T1/T2/air slots decide when a constructor is wanted;
                // other factories keep the generic builder target/queue rule,
                // but an urgent army gap blocks leading an empty queue with a
                // constructor instead of combat.
                bool wantCtor = (seqSlot == -1) ||
                                (seqSlot == -2 && queueSlotOk &&
                                 (!armyUrgent || factoryQueuedCtors == 0));
                if (wantCtor && ctorAllowed) {
                    toBuild = facCtor;
                    ctorHave[facCtor] = have + 1;
                    projectedBuilders++;
                }
            }
            bool scriptedRez = (seqSlot == -3);
            if (toBuild < 0 && !localDefenseUrgent && !rezPlanned &&
                (scriptedRez || nAdvFactoryOwned >= 1) &&
                resurrectDef >= 0 && rezHave < rezTarget &&
                u.commands < maxQueue && !isProducingDef(u.id, resurrectDef) &&
                defs.find(u.def) != defs.end()) {
                for (int opt : defs.at(u.def).buildOptions) {
                    if (opt == resurrectDef) {
                        toBuild = resurrectDef;
                        rezPlanned = true;
                        rezHave++;
                        break;
                    }
                }
            }
            bool navalFac = (u.def == navalFactoryDef || u.def == hoverFactoryDef);
            bool airFacCap = (u.def == airFactoryDef || u.def == advAirFactoryDef);
            float facArmyCap = navyValueTarget;
            if (airFacCap) facArmyCap = airValueTarget;
            else if (!navalFac) {
                facArmyCap = armyValueTarget;
                if (u.def == advFactoryDef || u.def == gantDef || u.def == advAirFactoryDef)
                    facArmyCap *= 2.5f;
            }
            float relevantValue = navalFac ? navyValue : (airFacCap ? airValue : armyValue);
            // Scripted combat slots get a modest headroom above the soft army
            // cap so a factory never stalls on a combat slot before the next
            // constructor slot in the rhythm can be queued.
            bool needCombatNow = (relevantValue < facArmyCap) ||
                                 localDefenseUrgent ||
                                 (combatInField < garrisonFloor) ||
                                 (seqSlot >= 0 &&
                                  relevantValue < facArmyCap * 1.5f);
            if (toBuild < 0 && needCombatNow && !facCombat.empty()) {
                bool airFac = (u.def == airFactoryDef || u.def == advAirFactoryDef);
                bool airSeen = enemyAirKnown;

                auto cheapestWithRole = [&](UnitRole want) -> int {
                    int best = -1;
                    for (int id : facCombat) {
                        auto dit = defs.find(id);
                        if (dit == defs.end() || dit->second.role != want) continue;
                        if (best < 0 || dit->second.costMetal < defs.at(best).costMetal) best = id;
                    }
                    return best;
                };

                std::vector<int> normalUnits;
                for (int id : facCombat) {
                    auto dit = defs.find(id);
                    if (dit == defs.end()) continue;
                    if (dit->second.role == UnitRole::AntiAir && !airSeen && !airFac) continue;
                    if (dit->second.role == UnitRole::Scout) continue;
                    normalUnits.push_back(id);
                }
                if (normalUnits.empty()) {
                    for (int id : facCombat) {
                        auto dit = defs.find(id);
                        if (dit != defs.end() && dit->second.role != UnitRole::AntiAir)
                            normalUnits.push_back(id);
                    }
                }
                if (normalUnits.empty()) normalUnits = facCombat;

                bool picked = false;
                // Scripted production slot: pick a unit of the requested role,
                // or the cheapest valid combat unit if this faction/tier lacks
                // that exact role. T1 labs keep mixing real combat units after
                // T2 instead of falling back to fodder-only output.
                if (seqSlot >= 0) {
                    int wantId = cheapestWithRole(UnitRole(seqSlot));
                    if (wantId < 0) {
                        for (int id : normalUnits) {
                            auto dit = defs.find(id);
                            if (dit == defs.end()) continue;
                            if (wantId < 0 ||
                                dit->second.costMetal < defs.at(wantId).costMetal)
                                wantId = id;
                        }
                    }
                    if (wantId >= 0) {
                        toBuild = wantId;
                        producedCounter++;
                        picked = true;
                    }
                }
                // Strong air answer: under enemy air, air plants bias toward
                // fighters and ground lines include mobile AA.
                if (!picked && airSeen && airFac) {
                    int ownFightersNow = 0;
                    for (const UnitInfo& o : ownUnits) {
                        if (o.beingBuilt || !o.isCombat) continue;
                        auto od = defs.find(o.def);
                        if (od != defs.end() && od->second.isAir &&
                            (od->second.role == UnitRole::AntiAir ||
                             od->second.aaDps > 0.01f))
                            ownFightersNow++;
                    }
                    for (const FactorySentOrder& so : sentFactoryOrders) {
                        auto sd = defs.find(so.defId);
                        if (sd != defs.end() && sd->second.isAir &&
                            (sd->second.role == UnitRole::AntiAir ||
                             sd->second.aaDps > 0.01f))
                            ownFightersNow++;
                    }
                    int desiredFighters = std::max(1, (enemyAir + enemyAirMem) / 2 +
                                                         int(airValue / 900.0f) + 1);
                    if (ownFightersNow < desiredFighters) {
                        int ftr = cheapestWithRole(UnitRole::AntiAir);
                        if (ftr >= 0) { toBuild = ftr; producedCounter++; picked = true; }
                    }
                } else if (!picked && airSeen && !airFac &&
                           (enemyAir >= 3 ? (producedCounter % 3) != 2
                                          : (producedCounter % 2) == 0)) {
                    int aa = cheapestWithRole(UnitRole::AntiAir);
                    if (aa >= 0) { toBuild = aa; producedCounter++; picked = true; }
                }

                // Role portfolio: value friendly roles, target shares from the
                // enemy army seen, then choose the unit adding the most
                // missing role value per effective metal (including a body/lag
                // cost for cheap high-count units).
                if (!picked) {
                    const int RCOUNT = int(UnitRole::Scout) + 1;
                    float roleHave[16] = {0.0f};
                    float enemyRole[16] = {0.0f};
                    for (const UnitInfo& o : ownUnits) {
                        if (o.beingBuilt || !o.isCombat || o.isMobileBuilder) continue;
                        auto dit = defs.find(o.def);
                        if (dit == defs.end()) continue;
                        int r = std::clamp(int(dit->second.role), 0, 15);
                        roleHave[r] += dit->second.costMetal;
                    }
                    // Include already-queued combat units and orders issued
                    // earlier this tick in role totals so multiple factories
                    // do not chase the same missing role together.
                    for (int r = 0; r < 16; ++r) roleHave[r] += tickRoleOrdered[r];
                    for (const FactorySentOrder& so : sentFactoryOrders) {
                        auto sdit = defs.find(so.defId);
                        if (sdit == defs.end()) continue;
                        const DefInfo& sd = sdit->second;
                        if (sd.isBuilder || !sd.canAttack || sd.speed <= 0.0f) continue;
                        int sr = std::clamp(int(sd.role), 0, 15);
                        roleHave[sr] += std::max(0.0f, sd.costMetal) * 0.65f;
                    }
                    if (cb->Unit_getCurrentCommands && cb->Unit_CurrentCommand_getId) {
                        for (const UnitInfo& qf : ownUnits) {
                            if (!qf.isFactory || qf.beingBuilt) continue;
                            int qn = std::min(8, cb->Unit_getCurrentCommands(aiId, qf.id));
                            for (int qi = 0; qi < qn; ++qi) {
                                int cid = cb->Unit_CurrentCommand_getId(aiId, qf.id, qi);
                                if (cid >= 0) continue;
                                auto qd = defs.find(-cid);
                                if (qd == defs.end()) continue;
                                const DefInfo& dd = qd->second;
                                if (dd.isBuilder || !dd.canAttack || dd.speed <= 0.0f)
                                    continue;
                                int r = std::clamp(int(dd.role), 0, 15);
                                roleHave[r] += std::max(0.0f, dd.costMetal);
                            }
                        }
                    }
                    float enemyRoleTotal = 0.0f;
                    for (int r = 0; r < 16; ++r) {
                        enemyRole[r] = enemyRoleMemory[r];
                        enemyRoleTotal += enemyRole[r];
                    }
                    auto enemyShare = [&](UnitRole r) -> float {
                        if (enemyRoleTotal <= 1.0f) return 0.0f;
                        return enemyRole[int(r)] / enemyRoleTotal;
                    };
                    Production::RoleWeights rw = Production::baseRoleWeights(airSeen, airFac);
                    float targetW[16];
                    for (int r = 0; r < 16; ++r) targetW[r] = rw.w[size_t(r)];
                    if (enemyShare(UnitRole::Heavy) >= 0.05f ||
                        enemyShare(UnitRole::Assault) >= 0.05f) {
                        targetW[int(UnitRole::Artillery)] += 0.7f;
                        targetW[int(UnitRole::Heavy)] += 0.55f;
                        targetW[int(UnitRole::Skirmish)] += 0.35f;
                    }
                    if (enemyShare(UnitRole::Artillery) >= 0.05f) {
                        targetW[int(UnitRole::Raider)] += 0.7f;
                        targetW[int(UnitRole::Assault)] += 0.35f;
                    }
                    if (enemyShare(UnitRole::Riot) >= 0.05f ||
                        enemyShare(UnitRole::Raider) >= 0.05f) {
                        targetW[int(UnitRole::Riot)] += 0.4f;
                        targetW[int(UnitRole::Skirmish)] += 0.35f;
                    }
                    if (enemyShare(UnitRole::AntiAir) >= 0.05f || enemyAir > 0) {
                        targetW[int(UnitRole::Artillery)] += 0.35f;
                        targetW[int(UnitRole::Heavy)] += 0.25f;
                    }
                    if (enemyShare(UnitRole::Bomber) >= 0.05f) {
                        targetW[int(UnitRole::AntiAir)] += 1.25f;
                    }
                    if (strategyMode == 3) {
                        targetW[int(UnitRole::Artillery)] += 0.55f;
                        targetW[int(UnitRole::Heavy)] += 0.35f;
                    } else if (strategyMode == 1) {
                        targetW[int(UnitRole::Raider)] += 0.45f;
                    }
                    if (airFac) {
                        for (int r = 0; r < RCOUNT; ++r) {
                            if (r == int(UnitRole::AntiAir) || r == int(UnitRole::Bomber) ||
                                r == int(UnitRole::Assault) || r == int(UnitRole::Raider))
                                continue;
                            targetW[r] *= 0.15f;
                        }
                    }
                    float wsum = 0.0f;
                    for (int r = 0; r < RCOUNT; ++r) wsum += targetW[r];
                    if (wsum < 0.01f) wsum = 1.0f;
                    float totalArmy = 1.0f;
                    for (int r = 0; r < RCOUNT; ++r) totalArmy += roleHave[r];
                    float desiredTotal = std::max(totalArmy, armyValueTarget);

                    float bestScore = -1.0f;
                    int bestId = -1;
                    for (int id : normalUnits) {
                        auto dit = defs.find(id);
                        if (dit == defs.end()) continue;
                        const DefInfo& cd = dit->second;
                        int r = std::clamp(int(cd.role), 0, 15);
                        if (cd.role == UnitRole::AntiAir && !airSeen && !airFac) continue;
                        float worth = unitCombatWorth(cd);
                        if (worth <= 0.0f) worth = std::max(1.0f, cd.costMetal);
                        // Body/lag cost makes cheap spam less efficient when a
                        // stronger unit can be built for the same role. Under a
                        // power stall energy cost is included so factories
                        // keep producing low-energy units instead of eating the
                        // remaining reserve.
                        float effCost = std::max(5.0f, cd.costMetal + 70.0f +
                                  (powerStalled ? std::max(0.0f, cd.costEnergy) * 1.5f
                                                : 0.0f));
                        float efficiency = worth / effCost;
                        float share = targetW[r] / wsum;
                        float roleTarget = desiredTotal * share * 0.85f;
                        float gapFactor = std::max(0.08f, roleTarget - roleHave[r]) /
                                          std::max(roleTarget, 1.0f);
                        float score = efficiency * (0.35f + 1.65f * gapFactor) *
                                      (0.5f + targetW[r]);
                        score *= Production::counterMixBonus(cd.role, enemyRole);
                        if (!enemyDefMix.empty()) {
                            float totalW = 0.0f, avgV = 0.0f;
                            for (const auto& em : enemyDefMix) {
                                auto ed = defs.find(em.first);
                                if (ed == defs.end()) continue;
                                avgV += em.second * Production::pairFightValue(cd, ed->second);
                                totalW += em.second;
                            }
                            if (totalW > 0.0f) {
                                avgV /= totalW;
                                score *= std::clamp(std::sqrt(std::max(0.08f, avgV)),
                                                    0.58f, 1.50f);
                            }
                        }
                        score *= unitTrackFactor(cd.id);
                        // Once T2 land production stands, T1 labs act as a
                        // cheap fodder/meat-shield stream: favor low-cost
                        // raider/riot bodies and leave heavies/artillery to T2.
                        if (u.def == factoryDef && nAdvFactoryOwned >= 1) {
                            score *= std::clamp(220.0f / std::max(50.0f, cd.costMetal),
                                                0.55f, 1.45f);
                            if (cd.role == UnitRole::Raider || cd.role == UnitRole::Riot)
                                score *= 1.60f;
                            else
                                score *= 0.42f;
                        }
                        if (score > bestScore || (std::fabs(score - bestScore) < 1e-5f &&
                                                  cd.costMetal < defs[bestId].costMetal)) {
                            bestScore = score; bestId = id;
                        }
                    }
                    if (bestId >= 0) {
                        toBuild = bestId;
                        producedCounter++;
                        picked = true;
                    }
                }
                if (!picked) {
                    // Guaranteed fallback: cheapest valid unit.
                    int cheapest = normalUnits[0];
                    for (int id : normalUnits) {
                        if (defs[id].costMetal < defs[cheapest].costMetal) cheapest = id;
                    }
                    toBuild = cheapest;
                    producedCounter++;
                }
            }
            if (toBuild >= 0 && issueBuild(u.id, toBuild, 0, 0, true)) {
                if (factoryOrderLogCount < 120) {
                    factoryOrderLogCount++;
                    char fbuf[180];
                    std::snprintf(fbuf, sizeof(fbuf),
                                  "unit order #%d: %s from %s",
                                  factoryOrderLogCount, defName(toBuild).c_str(),
                                  defName(u.def).c_str());
                    log(fbuf);
                }
                if (seqSlot != -2) {
                    if (u.def == factoryDef) t1LandOrderIndex++;
                    else if (u.def == advFactoryDef) t2LandOrderIndex++;
                    else if (u.def == airFactoryDef) airOrderIndex++;
                }
                if (!isPendingSentOrder(toBuild, u.id))
                    sentFactoryOrders.push_back({u.id, toBuild, frame});
                auto bd = defs.find(toBuild);
                auto toIt = tickOrderedDef.find(toBuild);
                if (toIt == tickOrderedDef.end()) tickOrderedDef[toBuild] = 1;
                else toIt->second++;
                if (bd != defs.end() && !bd->second.isBuilder &&
                    bd->second.canAttack && bd->second.speed > 0.0f) {
                    float mCost = std::max(0.0f, bd->second.costMetal);
                    armyValue += mCost;
                    int rr = std::clamp(int(bd->second.role), 0, 15);
                    tickRoleOrdered[rr] += mCost;
                    queuedCombatCount++;
                    liveCombat++;
                }
            }
        }
        if (frame - lastFactoryQueueLogFrame >= 600) {
            lastFactoryQueueLogFrame = frame;
            int idleLines = 0, totalQueued = 0;
            if (cb->Unit_getCurrentCommands && cb->Unit_CurrentCommand_getId) {
                for (const UnitInfo& f : ownUnits) {
                    if (!f.isFactory || f.beingBuilt) continue;
                    int ncmd = std::min(8, cb->Unit_getCurrentCommands(aiId, f.id));
                    int pending = 0;
                    for (int ci = 0; ci < ncmd; ++ci)
                        if (cb->Unit_CurrentCommand_getId(aiId, f.id, ci) < 0) pending++;
                    totalQueued += pending;
                    if (pending == 0) idleLines++;
                }
            }
            char fqbuf[220];
            std::snprintf(fqbuf, sizeof(fqbuf),
                          "factory queue: sent=%d retired=%d engineQueued=%d idleLines=%d armyValue=%.0f target=%.0f",
                          int(sentFactoryOrders.size()), sentOrdersRetiredCount,
                          totalQueued, idleLines, armyValue, armyValueTarget);
            log(fqbuf);
        }
    }

    bool issueStockpile(int unitId, bool queueFive) {
        if (!cb->Engine_handleCommand || unitId < 0) return false;
        SStockpileUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = queueFive ? UNIT_COMMAND_OPTION_SHIFT_KEY : 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        bool ok = cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                           COMMAND_UNIT_STOCKPILE, &cmd) == 0;
        if (ok) statsStockpileOrders++;
        return ok;
    }

    bool issueAttackArea(int unitId, float x, float y, float z, float radius) {
        if (!cb->Engine_handleCommand || unitId < 0) return false;
        SAttackAreaUnitCommand cmd{};
        cmd.unitId = unitId;
        cmd.groupId = -1;
        cmd.options = 0;
        cmd.timeOut = std::numeric_limits<int>::max();
        float pos[3] = {x, y, z};
        cmd.toAttackPos_posF3 = pos;
        cmd.radius = radius;
        return cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                        COMMAND_UNIT_ATTACK_AREA, &cmd) == 0;
    }

    void runResourceShare() {
        if (frame == 0 || frame % 900 != 0) return;
        if (!cb->Economy_getCurrent || !cb->Economy_getStorage ||
            !cb->Game_getTeams || !cb->Game_getTeamAllyTeam ||
            !cb->Game_getTeamResourceCurrent || !cb->Game_getTeamResourceStorage ||
            !cb->Engine_handleCommand) return;
        int nTeams = std::clamp(cb->Game_getTeams(aiId), 1, 16);
        int myAlly = cb->Game_getTeamAllyTeam(aiId, team);
        auto shareOne = [&](int resId, float minAmount, const char* resName) -> bool {
            if (resId < 0) return false;
            float cur = cb->Economy_getCurrent(aiId, resId);
            float store = cb->Economy_getStorage(aiId, resId);
            if (store <= 1.0f) return false;
            bool overflow = cur >= store * 0.72f;
            bool emergencyDonor = cur >= store * 0.50f;
            if (!overflow && !emergencyDonor) return false;
            int bestTeam = -1;
            float bestCur = 1e30f, bestStore = 0.0f;
            for (int t = 0; t < nTeams; ++t) {
                if (t == team) continue;
                if (cb->Game_getTeamAllyTeam(aiId, t) != myAlly) continue;
                float ac = cb->Game_getTeamResourceCurrent(aiId, t, resId);
                float as = cb->Game_getTeamResourceStorage(aiId, t, resId);
                if (as <= 1.0f || ac < 0.0f) continue;
                bool critical = ac < as * 0.15f;
                if (overflow) {
                    if (ac >= as * 0.50f || ac >= cur * 0.70f) continue;
                } else {
                    // Emergency-only donor: give just enough to a critically
                    // starved ally while preserving our own working reserve.
                    if (!critical || ac >= cur * 0.55f) continue;
                }
                if (ac < bestCur) {
                    bestCur = ac; bestStore = as; bestTeam = t;
                }
            }
            if (bestTeam < 0) return false;
            float reserve = overflow ? store * 0.55f : store * 0.45f;
            if (cur <= reserve + 1.0f) return false;
            float cap = overflow ? store * 0.25f : store * 0.15f;
            float amount = std::min(cap, cur - reserve);
            amount = std::min(amount, bestStore - bestCur);
            if (amount < minAmount) return false;
            SSendResourcesCommand cmd{};
            cmd.resourceId = resId;
            cmd.amount = amount;
            cmd.receivingTeamId = bestTeam;
            cmd.ret_isExecuted = false;
            if (cb->Engine_handleCommand(aiId, COMMAND_TO_ID_ENGINE, -1,
                                         COMMAND_SEND_RESOURCES, &cmd) == 0) {
                char shb[190];
                std::snprintf(shb, sizeof(shb),
                              "resource share: %s %.0f -> team=%d %s",
                              resName, amount, bestTeam,
                              overflow ? "overflow" : "critical");
                log(shb);
                return true;
            }
            return false;
        };
        // Share overflow freely, and help a critically starved ally even from a
        // moderate reserve.
        shareOne(metalId, 25.0f, "metal");
        shareOne(energyId, 150.0f, "energy");
    }

    void runStrategic() {
        if (antinukeDef < 0 && nukeDef < 0 && lrpcDef < 0) return;
        // LRPC battery: all long-range guns focus one high-value cluster.
        if (lrpcDef >= 0 && frame - lastLrpcFocusFrame >= 300) {
            std::vector<int> lrpcs;
            for (const UnitInfo& u : ownUnits) {
                if (!u.beingBuilt && !u.stunned && u.def == lrpcDef) lrpcs.push_back(u.id);
            }
            if (!lrpcs.empty()) {
                float lx = enemyBase[0], ly = enemyBase[1], lz = enemyBase[2];
                float best = -1.0f;
                int bestDef = -1;
                int bestId = -1;
                for (size_t ei = 0; ei < enemies.size(); ++ei) {
                    const EnemyInfo& e = enemies[ei];
                    if (e.radarOnly) continue;
                    if (e.x <= 0.0f || e.z <= 0.0f) continue;
                    float sc = std::max(10.0f, e.power);
                    if (e.isEconomy) sc *= 1.5f;
                    if (e.role == UnitRole::Artillery || e.role == UnitRole::Heavy) sc *= 1.4f;
                    if (e.isNuke || e.isAntiNuke) sc *= 1.6f;
                    if (auto edef = defs.find(e.def); edef != defs.end() &&
                        edef->second.shieldRadius > 1.0f)
                        sc *= 1.5f;
                    enemyGrid.query(e.x, e.z, 320.0f, gridScratch);
                    for (int oi : gridScratch) {
                        if (oi < 0 || oi >= int(enemies.size()) || oi == int(ei))
                            continue;
                        const EnemyInfo& o = enemies[size_t(oi)];
                        if (dist2D(e.x, e.z, o.x, o.z) < 320.0f) {
                            float ow = std::max(10.0f, o.power) * 0.5f;
                            if (o.isAntiNuke || o.isNuke) ow *= 1.4f;
                            sc += ow;
                        }
                    }
                    if (sc > best) {
                        best = sc; lx = e.x; ly = e.y; lz = e.z;
                        bestDef = e.def; bestId = e.id;
                    }
                }
                if (frame - lastLrpcTargetLogFrame >= 300) {
                    lastLrpcTargetLogFrame = frame;
                    char lrbuf[200];
                    std::snprintf(lrbuf, sizeof(lrbuf),
                                  "lrpc target: %s#%d at (%.0f,%.0f) score=%.0f guns=%d",
                                  bestDef >= 0 ? defName(bestDef).c_str() : "enemy_base",
                                  bestId, lx, lz, std::max(0.0f, best),
                                  int(lrpcs.size()));
                    log(lrbuf);
                }
                for (int id : lrpcs) issueAttackArea(id, lx, ly, lz, 320.0f);
                lastLrpcFocusFrame = frame;
            }
        }
        int enemyNukesVisible = 0;
        for (const EnemyInfo& e : enemies)
            if (e.isNuke && !e.radarOnly) enemyNukesVisible++;
        std::vector<int> readyNukes;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || u.stunned) continue;
            bool isAnti = (antinukeDef >= 0 && u.def == antinukeDef);
            bool isNuke = (nukeDef >= 0 && u.def == nukeDef);
            if (!isAnti && !isNuke) continue;
            auto sdit = defs.find(u.def);
            if (sdit != defs.end() && sdit->second.stockpileKnown && sdit->second.stockpileDef < 0)
                continue;
            int stock = cb->Unit_getStockpile ? cb->Unit_getStockpile(aiId, u.id) : 0;
            int queued = cb->Unit_getStockpileQueued ? cb->Unit_getStockpileQueued(aiId, u.id) : 0;
            int wantStock = isNuke ? 4
                                   : std::clamp(8 + enemyNukesVisible * 3, 8, 20);
            if (isAnti && frame - lastAntinukeReserveLogFrame >= 600) {
                lastAntinukeReserveLogFrame = frame;
                char anrbuf[170];
                std::snprintf(anrbuf, sizeof(anrbuf),
                              "antinuke reserve: target=%d enemyNukes=%d stock=%d/%d",
                              wantStock, enemyNukesVisible, stock, stock + queued);
                log(anrbuf);
            }
            if (stock + queued < wantStock) {
                if (cb->Unit_getStockpile && cb->Unit_getStockpileQueued) {
                    issueStockpile(u.id, true);
                }
            }
            if (isNuke && stock > 0) {
                auto lit = lastNukeLaunchFrame.find(u.id);
                if (lit == lastNukeLaunchFrame.end() || frame - lit->second > 180)
                    readyNukes.push_back(u.id);
            }
        }
        if (readyNukes.empty()) {
            nukeMassSinceFrame = -1;
            return;
        }
        // Choose the highest-value visible enemy cluster for a mass volley,
        // discounting clusters covered by enemy anti-nuke so missiles are
        // spent on a target the shield cannot intercept (or where saturation
        // is actually worthwhile). Fall back to the mirrored enemy start.
        float tx = enemyBase[0], ty = enemyBase[1], tz = enemyBase[2];
        float bestScore = -1.0f;
        int bestAntiCover = 0;
        for (const EnemyInfo& e : enemies) {
            if (e.radarOnly) continue;
            if (e.x <= 0.0f || e.z <= 0.0f) continue;
            float cluster = 0.0f;
            enemyGrid.query(e.x, e.z, 350.0f, gridScratch);
            for (int oi : gridScratch) {
                if (oi < 0 || oi >= int(enemies.size())) continue;
                const EnemyInfo& o = enemies[size_t(oi)];
                if (dist2D(e.x, e.z, o.x, o.z) > 350.0f) continue;
                float p = std::max(10.0f, o.power);
                if (o.isEconomy || o.isNuke || o.isExtractor) p *= 1.4f;
                cluster += p;
            }
            int antiCover = 0;
            enemyGrid.query(e.x, e.z, 950.0f, gridScratch);
            for (int oi : gridScratch) {
                if (oi < 0 || oi >= int(enemies.size())) continue;
                const EnemyInfo& o = enemies[size_t(oi)];
                if (o.isAntiNuke && dist2D(e.x, e.z, o.x, o.z) < 950.0f)
                    antiCover++;
            }
            // With enough ready missiles to saturate the covering anti-nuke
            // systems, the guarded cluster is worthwhile again; otherwise
            // discount it to spend the volley on an unguarded target.
            bool saturate = int(readyNukes.size()) >= antiCover + 1;
            float score = saturate
                              ? cluster * (antiCover > 0 ? 1.05f : 1.0f)
                              : cluster / (1.0f + 4.0f * float(antiCover));
            if (e.isAntiNuke) score *= 1.2f;
            if (score > bestScore) {
                bestScore = score;
                bestAntiCover = antiCover;
                tx = e.x; ty = e.y; tz = e.z;
            }
        }
        int antiNear = 0;
        enemyGrid.query(tx, tz, 900.0f, gridScratch);
        for (int oi : gridScratch) {
            if (oi < 0 || oi >= int(enemies.size())) continue;
            const EnemyInfo& e = enemies[size_t(oi)];
            if (e.isAntiNuke && dist2D(e.x, e.z, tx, tz) < 900.0f) antiNear++;
        }
        (void)bestAntiCover;
        // Mass missiles so a volley can overwhelm anti-nukes; with no
        // anti-nuke nearby a single ready silo fires right away.
        int need = std::max(1, std::min(4, antiNear));
        if (nukeMassSinceFrame < 0) nukeMassSinceFrame = frame;
        bool timeout = frame - nukeMassSinceFrame > 1800;
        if (int(readyNukes.size()) < need && !timeout) return;
        if (frame - lastStrategicTargetLogFrame >= 300) {
            lastStrategicTargetLogFrame = frame;
            char stbuf[200];
            std::snprintf(stbuf, sizeof(stbuf),
                          "strategic target: nuke (%.0f,%.0f) antiNear=%d score=%.0f ready=%d",
                          tx, tz, antiNear, std::max(0.0f, bestScore),
                          int(readyNukes.size()));
            log(stbuf);
        }
        for (int id : readyNukes) {
            if (issueAttackArea(id, tx, ty, tz, 320.0f)) {
                lastNukeLaunchFrame[id] = frame;
                statsLaunchOrders++;
            }
        }
        nukeMassSinceFrame = -1;
    }

    // Simple threat-grid route heuristic: when the straight line to a target
    // crosses a strongly remembered enemy cluster (and the target itself is not
    // that cluster), steer the unit via a point offset to the safer side.
    bool threatDetour(float fx, float fz, float tx, float tz, float& ox, float& oz) const {
        if (threatMap.empty()) return false;
        float d = dist2D(fx, fz, tx, tz);
        if (d < 550.0f) return false;
        float worst = 0.0f, wx = 0.0f, wz = 0.0f;
        for (float frac : {0.30f, 0.50f, 0.70f}) {
            float px = fx + (tx - fx) * frac;
            float pz = fz + (tz - fz) * frac;
            float th = threatAt(px, pz);
            if (th > worst) { worst = th; wx = px; wz = pz; }
        }
        if (worst < 1200.0f) return false;
        if (dist2D(wx, wz, tx, tz) < 500.0f) return false; // target is the fight itself
        float dx = tx - fx, dz = tz - fz;
        float len = std::sqrt(dx * dx + dz * dz);
        if (len < 1.0f) return false;
        float nx = -dz / len, nz = dx / len;
        bool got = false;
        float bestThreat = 1e30f, bestX = 0.0f, bestZ = 0.0f;
        static const float sideDists[] = {620.0f, 900.0f};
        for (float sd : sideDists) {
            for (int side = -1; side <= 1; side += 2) {
                float px = wx + nx * sd * float(side);
                float pz = wz + nz * sd * float(side);
                px = clampMapX(px, 260.0f);
                pz = clampMapZ(pz, 260.0f);
                if (!isUnitOpenGround(px, pz, 80.0f, 48.0f)) continue;
                if (dist2D(fx, fz, px, pz) < 150.0f) continue;
                float th = threatAt(px, pz);
                if (th < bestThreat) {
                    bestThreat = th; bestX = px; bestZ = pz; got = true;
                }
            }
            if (got) break;
        }
        if (!got) return false;
        ox = bestX; oz = bestZ;
        return true;
    }

    bool findRecoveryWaypoint(float ux, float uz, float tx, float tz,
                              int unitId, float& ox, float& oz) const {
        float dx = tx - ux, dz = tz - uz;
        float len = std::sqrt(dx * dx + dz * dz);
        float baseAng = (len > 1.0f) ? std::atan2(dz, dx) : 0.0f;
        int parity = (unitId & 1) ? 1 : -1;
        static const float offsets[] = {0.65f, 1.05f, 1.55f, 2.05f, 2.55f, 0.35f, 3.0f};
        static const float radii[] = {230.0f, 150.0f, 330.0f};
        for (float r : radii) {
            for (float off : offsets) {
                float a = baseAng + parity * off;
                float px = ux + std::cos(a) * r;
                float pz = uz + std::sin(a) * r;
                if (!isUnitOpenGround(px, pz, 55.0f, 42.0f)) continue;
                if (pathCrossesWater(ux, uz, px, pz)) continue;
                ox = px; oz = pz;
                return true;
            }
        }
        return false;
    }

    void updateSquadStates(bool defend, bool attacking) {
        // Explicit squad state machine: Forming/Regrouping when not committed,
        // Moving/Engaged while attacking or defending, FallingBack for a mauled
        // squad. Gives every squad one visible state and keeps the committed
        // join window coherent with the main wave.
        squadFallingBack.clear();
        int stateCount[5] = {0, 0, 0, 0, 0};
        std::unordered_map<int, float> hpSum, hpMax;
        std::unordered_map<int, int> cnt;
        std::unordered_map<int, float> cx, cz;
        std::unordered_map<int, float> squadPower;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt) continue;
            auto sit = squadByUnit.find(u.id);
            if (sit == squadByUnit.end()) continue;
            int sid = sit->second;
            hpSum[sid] += u.health;
            hpMax[sid] += u.maxHealth;
            cnt[sid] += 1;
            cx[sid] += u.x; cz[sid] += u.z;
            auto ud = defs.find(u.def);
            if (ud != defs.end()) {
                float hpF = (u.maxHealth > 1.0f)
                                ? std::clamp(u.health / u.maxHealth, 0.25f, 1.0f) : 1.0f;
                squadPower[sid] += Military::combatPower(ud->second, false,
                                                         ud->second.speed <= 1.0f) * hpF;
            }
        }
        squadAssessRatio.clear();
        float assessOwn = 0.0f, assessEnemy = 0.0f;
        int assessWeak = 0;
        for (const auto& kv : cnt) {
            int sid = kv.first;
            int n = std::max(1, kv.second);
            float ax = cx[sid] / float(n), az = cz[sid] / float(n);
            float hpFrac = (hpMax[sid] > 1.0f)
                               ? std::clamp(hpSum[sid] / hpMax[sid], 0.0f, 1.0f) : 1.0f;
            float nearEnemy = 1e9f;
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly || e.isEconomy || e.isConstructor || e.isExtractor) continue;
                nearEnemy = std::min(nearEnemy, dist2D(ax, az, e.x, e.z));
            }
            bool anyCommitted = false;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                auto sit = squadByUnit.find(u.id);
                if (sit != squadByUnit.end() && sit->second == sid &&
                    waveCommitted.count(u.id)) { anyCommitted = true; break; }
            }
            // Local squad assessment: compare this squad's health-weighted
            // combat power with enemy combat power within reach of its
            // centroid, calibrated by the fight ledger. A locally losing
            // mauled squad falls back as a whole instead of feeding singles.
            float localEnemyPower = 0.0f;
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly || e.isConstructor || e.isExtractor) continue;
                if (dist2D(ax, az, e.x, e.z) > 950.0f) continue;
                auto ed = defs.find(e.def);
                if (ed == defs.end()) continue;
                float ehpF = (e.maxHealth > 1.0f)
                                 ? std::clamp(e.health / e.maxHealth, 0.25f, 1.0f) : 1.0f;
                float ep = Military::combatPower(ed->second, false,
                                                 ed->second.speed <= 1.0f);
                if (ep <= 0.01f) ep = std::max(10.0f, e.power) * 0.25f;
                localEnemyPower += ep * ehpF;
            }
            float ownP = std::max(1.0f, squadPower[sid]) * calibratedCombatScale;
            float ratio = ownP / (ownP + localEnemyPower + 1.0f);
            if (localEnemyPower > 1.0f) {
                squadAssessRatio[sid] = ratio;
                assessOwn += ownP;
                assessEnemy += localEnemyPower;
                if (ratio < 0.42f) assessWeak++;
            }
            bool localLosing = localEnemyPower > 40.0f && ratio < 0.42f &&
                               hpFrac < 0.68f && nearEnemy < 900.0f;
            int st = 0;
            if (defend) st = 2;
            else if (frame < regroupUntilFrame) st = 4;
            else if (!attacking) st = 0;
            else if (hpFrac < 0.34f && nearEnemy < 1000.0f) st = 3;
            else if (localLosing) st = 3;
            else if (anyCommitted && nearEnemy < 750.0f) st = 2;
            else if (anyCommitted) st = 1;
            if (st == 3) squadFallingBack.insert(sid);
            auto old = squadState.find(sid);
            if (old == squadState.end() || old->second != st) {
                squadState[sid] = st;
                squadStateSince[sid] = frame;
            }
            stateCount[st]++;
        }
        for (auto it = squadState.begin(); it != squadState.end();) {
            if (!cnt.count(it->first)) it = squadState.erase(it);
            else ++it;
        }
        if (frame - lastSquadAssessLogFrame >= 300) {
            lastSquadAssessLogFrame = frame;
            char sab[200];
            std::snprintf(sab, sizeof(sab),
                          "squad assess: squads=%zu own=%.0f enemy=%.0f weak=%d cal=%.2f focusSkips=%d",
                          squadPower.size(), assessOwn, assessEnemy, assessWeak,
                          calibratedCombatScale, focusDoseSkips);
            log(sab);
        }
        if (frame - lastSquadStateLogFrame >= 600) {
            lastSquadStateLogFrame = frame;
            char sqbuf[190];
            float totalHp = 0.0f, totalMax = 0.0f;
            for (const auto& kv : hpSum) {
                totalHp += kv.second;
                totalMax += hpMax[kv.first];
            }
            float avgHp = totalMax > 1.0f ? std::clamp(totalHp / totalMax, 0.0f, 1.0f) : 1.0f;
            std::snprintf(sqbuf, sizeof(sqbuf),
                          "squad state: forming=%d moving=%d engaged=%d falling=%d regrouping=%d avgHp=%.2f",
                          stateCount[0], stateCount[1], stateCount[2],
                          stateCount[3], stateCount[4], avgHp);
            log(sqbuf);
        }
    }

    void updateSquads() {
        std::unordered_set<int> combatIds;
        for (const UnitInfo& u : ownUnits)
            if (u.isCombat && !u.beingBuilt) combatIds.insert(u.id);
        for (auto it = squadByUnit.begin(); it != squadByUnit.end();) {
            if (!combatIds.count(it->first)) it = squadByUnit.erase(it);
            else ++it;
        }
        std::unordered_map<int, int> counts;
        for (const auto& kv : squadByUnit) counts[kv.second]++;
        // Fold stranded single-unit squads into another group so groups do not
        // fragment permanently after losses.
        bool merged = true;
        while (merged) {
            merged = false;
            int single = -1;
            for (const auto& kv : counts) {
                if (kv.second == 1) { single = kv.first; break; }
            }
            if (single < 0 || counts.size() <= 1) break;
            int target = -1, bestCount = 1000000;
            for (const auto& kv : counts) {
                if (kv.first == single) continue;
                if (kv.second < bestCount) { bestCount = kv.second; target = kv.first; }
            }
            if (target < 0) break;
            for (auto& kv : squadByUnit)
                if (kv.second == single) kv.second = target;
            counts[target] += 1;
            counts.erase(single);
            merged = true;
        }
        const int targetSize = 4;
        const int maxSquads = 6;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt) continue;
            if (squadByUnit.count(u.id)) continue;
            int target = -1, bestCount = 1000000;
            for (const auto& kv : counts) {
                if (kv.second < bestCount) { bestCount = kv.second; target = kv.first; }
            }
            bool needNew = (target < 0) ||
                           (bestCount >= targetSize && int(counts.size()) < maxSquads);
            if (needNew) {
                target = nextSquadId++;
                counts[target] = 0;
            }
            squadByUnit[u.id] = target;
            counts[target]++;
        }
        std::vector<int> ids;
        ids.reserve(counts.size());
        for (const auto& kv : counts) ids.push_back(kv.first);
        std::sort(ids.begin(), ids.end());
        std::unordered_map<int, int> indexById;
        for (size_t i = 0; i < ids.size(); ++i) indexById[ids[i]] = int(i);
        squadCountActive = int(ids.size());
        squadIndexByUnit.clear();
        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt) continue;
            auto sit = squadByUnit.find(u.id);
            if (sit == squadByUnit.end()) continue;
            auto iit = indexById.find(sit->second);
            if (iit != indexById.end()) squadIndexByUnit[u.id] = iit->second;
        }
    }

    bool isFlankSquadUnit(int unitId) const {
        if (squadCountActive <= 1) return false;
        auto it = squadIndexByUnit.find(unitId);
        return it != squadIndexByUnit.end() && it->second > 0;
    }

    void squadAnchorForUnit(int unitId, float cx, float cz, float flankRadius,
                            float& ax, float& az) const {
        ax = cx; az = cz;
        if (squadCountActive <= 1) return;
        auto it = squadIndexByUnit.find(unitId);
        if (it == squadIndexByUnit.end() || it->second <= 0) return;
        int flankCount = std::max(1, squadCountActive - 1);
        int fi = std::min(it->second - 1, flankCount - 1);
        float angle = float(fi) * 2.0f * PI / float(flankCount) + 0.37f;
        float px = clampMapX(cx + std::cos(angle) * flankRadius, 180.0f);
        float pz = clampMapZ(cz + std::sin(angle) * flankRadius, 180.0f);
        if (isUnitOpenGround(px, pz, 60.0f, 45.0f)) { ax = px; az = pz; }
    }

    void rallyPointForUnit(const UnitInfo& u, float& x, float& z,
                           float baseX, float baseZ) const {
        float bx = baseX, bz = baseZ;
        squadAnchorForUnit(u.id, baseX, baseZ, 195.0f, bx, bz);
        x = bx; z = bz;
        long long uid = static_cast<long long>(u.id);
        float a = float((uid * 37) % 360) * PI / 180.0f;
        float r = (squadCountActive > 1)
                      ? 55.0f + float((u.id / 7) % 3) * 22.0f
                      : 105.0f + float((u.id / 7) % 3) * 45.0f;
        float px = bx + std::cos(a) * r;
        float pz = bz + std::sin(a) * r;
        if (isUnitOpenGround(px, pz, 45.0f, 35.0f)) { x = px; z = pz; }
    }

    void formationPointForUnit(const UnitInfo& u, float cx, float cz,
                               float baseR, float& x, float& z,
                               float flankRadius = 230.0f) const {
        float bx = cx, bz = cz;
        squadAnchorForUnit(u.id, cx, cz, flankRadius, bx, bz);
        x = bx; z = bz;
        auto dit = defs.find(u.def);
        bool rear = false, front = false;
        if (dit != defs.end()) {
            rear = dit->second.role == UnitRole::Artillery ||
                   dit->second.role == UnitRole::Skirmish || dit->second.isAir;
            front = dit->second.role == UnitRole::Heavy ||
                    dit->second.role == UnitRole::Assault;
        }
        float dx = 0.0f, dz = 0.0f;
        Military::formationOffset(u.id, baseR, rear, front, dx, dz);
        float px = bx + dx;
        float pz = bz + dz;
        if (isUnitOpenGround(px, pz, 45.0f, 35.0f)) {
            x = px; z = pz;
        } else if ((bx != cx || bz != cz) && isUnitOpenGround(bx, bz, 45.0f, 35.0f)) {
            x = bx; z = bz;
        } else {
            x = cx; z = cz;
        }
    }

    // Lightweight constructor escort: while a builder is far out and an enemy
    // is visible nearby, keep one nearby uncommitted combat unit guarding it.
    // Releases when the builder returns near home or the local threat clears.
    void runBuilderEscorts() {
        if (ownUnits.empty()) return;
        for (auto it = builderEscorts.begin(); it != builderEscorts.end();) {
            int escortId = it->first;
            int builderId = it->second;
            const UnitInfo* escort = nullptr;
            const UnitInfo* builder = nullptr;
            for (const UnitInfo& u : ownUnits) {
                if (u.id == escortId) escort = &u;
                if (u.id == builderId) builder = &u;
            }
            if (!escort || !escort->isCombat || escort->beingBuilt ||
                !builder || !isConstructionUnit(*builder)) {
                if (escort) issueStop(escortId);
                it = builderEscorts.erase(it);
                continue;
            }
            bool threatNear = false;
            float bestD = 1700.0f;
            for (const EnemyInfo& e : enemies) {
                if (e.isEconomy || e.isConstructor || e.isExtractor) continue;
                float d = dist2D(e.x, e.z, builder->x, builder->z);
                if (d < bestD) { bestD = d; threatNear = true; }
            }
            bool nearHome = dist2D(builder->x, builder->z, home[0], home[2]) < 900.0f;
            if (nearHome || !threatNear) {
                issueStop(escortId);
                it = builderEscorts.erase(it);
                continue;
            }
            if (escort->commands == 0 && currentGuardTarget(escortId) != builderId)
                issueGuard(escortId, builderId);
            ++it;
        }
        int totalCombatNow = 0;
        for (const UnitInfo& u : ownUnits)
            if (u.isCombat && !u.beingBuilt) totalCombatNow++;
        int maxBuilderEscorts = totalCombatNow <= 0 ? 0 :
            std::clamp(totalCombatNow / 6, 1, 4);
        for (const UnitInfo& b : ownUnits) {
            if (int(builderEscorts.size()) >= maxBuilderEscorts) break;
            if (!isConstructionUnit(b) || b.stunned) continue;
            bool already = false;
            for (const auto& kv : builderEscorts)
                if (kv.second == b.id) { already = true; break; }
            if (already) continue;
            if (dist2D(b.x, b.z, home[0], home[2]) < 1200.0f) continue;
            const EnemyInfo* close = nullptr;
            float bestEnemy = 1800.0f;
            for (const EnemyInfo& e : enemies) {
                if (e.isEconomy || e.isConstructor || e.isExtractor) continue;
                float d = dist2D(e.x, e.z, b.x, b.z);
                if (d < bestEnemy) { bestEnemy = d; close = &e; }
            }
            if (!close) continue;
            const UnitInfo* bestEscort = nullptr;
            float bestScore = 1e30f;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt || u.stunned) continue;
                if (builderEscorts.count(u.id) || waveCommitted.count(u.id) ||
                    homeGuardIds.count(u.id))
                    continue;
                auto dit = defs.find(u.def);
                if (dit == defs.end()) continue;
                const DefInfo& d = dit->second;
                bool canHitAir = (d.role == UnitRole::AntiAir || d.aaDps > 0.01f);
                if (close->isAir && !canHitAir) continue;
                float dist = dist2D(u.x, u.z, b.x, b.z);
                if (dist > 2200.0f) continue;
                float score = dist + d.costMetal * 0.4f;
                if (!close->isAir && (d.role == UnitRole::Raider ||
                                      d.role == UnitRole::Assault))
                    score -= 180.0f;
                if (close->isAir && canHitAir) score -= 220.0f;
                if (score < bestScore) { bestScore = score; bestEscort = &u; }
            }
            if (!bestEscort) continue;
            if (!issueGuard(bestEscort->id, b.id)) continue;
            builderEscorts[bestEscort->id] = b.id;
            if (frame - lastEscortLogFrame >= 300) {
                lastEscortLogFrame = frame;
                char ebuf[190];
                std::snprintf(ebuf, sizeof(ebuf),
                              "escort assigned: %s#%d guards %s#%d at (%.0f,%.0f)",
                              defName(bestEscort->def).c_str(), bestEscort->id,
                              defName(b.def).c_str(), b.id, b.x, b.z);
                log(ebuf);
            }
        }
    }

    // Lightweight fight ledger: watch own combat health and LOS enemy health
    // while forces are in contact, then nudge the fallback ratio within a
    // bounded range based on the observed health exchange.
    void updateFightLedger() {
        auto enemyCombat = [&](const EnemyInfo& e) -> bool {
            if (e.radarOnly || e.isEconomy || e.isConstructor || e.isExtractor)
                return false;
            auto dit = defs.find(e.def);
            if (dit == defs.end()) return true;
            const DefInfo& d = dit->second;
            return d.canAttack &&
                   (d.weaponRange > 1.0f || d.dps > 0.01f || d.aaDps > 0.01f);
        };
        std::unordered_map<int, float> ownNow, enemyNow;
        std::unordered_map<int, int> ownDefNow;
        float ownSum = 0.0f, enemySum = 0.0f;
        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt || u.isMobileBuilder) continue;
            float hp = (u.maxHealth > 0.0f && u.health > 0.0f)
                           ? std::min(u.health, u.maxHealth) : 0.0f;
            if (hp <= 0.0f) continue;
            ownNow[u.id] = hp;
            ownDefNow[u.id] = u.def;
            ownSum += hp;
        }
        for (const EnemyInfo& e : enemies) {
            if (e.radarOnly) continue;
            if (!enemyCombat(e)) continue;
            float hp = (e.maxHealth > 0.0f && e.health > 0.0f)
                           ? std::min(e.health, e.maxHealth) : 0.0f;
            if (hp <= 0.0f) continue;
            enemyNow[e.id] = hp;
            enemySum += hp;
        }
        bool engaged = false;
        if (!ownNow.empty() && !enemyNow.empty() && !ownUnitGrid.empty()) {
            for (const EnemyInfo& e : enemies) {
                if (!enemyCombat(e)) continue;
                gridScratch.clear();
                ownUnitGrid.query(e.x, e.z, 1800.0f, gridScratch);
                for (int idx : gridScratch) {
                    if (idx < 0 || idx >= int(ownUnits.size())) continue;
                    const UnitInfo& u = ownUnits[idx];
                    if (u.isCombat && !u.beingBuilt && !u.isMobileBuilder) {
                        engaged = true; break;
                    }
                }
                if (engaged) break;
            }
        }
        if (engaged) {
            // Track record exposure: combat units actually in contact accrue
            // exposure value; units that disappear accrue a loss debit.
            for (const auto& kv : ownDefNow) {
                auto dit = defs.find(kv.second);
                if (dit != defs.end())
                    unitCombatExposure[kv.second] += std::max(5.0f, dit->second.costMetal) * 0.08f;
            }
            for (const auto& kv : prevCombatDef) {
                if (ownDefNow.find(kv.first) != ownDefNow.end()) continue;
                auto dit = defs.find(kv.second);
                if (dit != defs.end())
                    unitCombatLoss[kv.second] += std::max(5.0f, dit->second.costMetal);
            }
            float ownLost = 0.0f, enemyLost = 0.0f;
            for (const auto& kv : prevOwnCombatHealth) {
                auto it = ownNow.find(kv.first);
                float left = (it == ownNow.end()) ? 0.0f : it->second;
                if (left < kv.second) ownLost += kv.second - left;
            }
            for (const auto& kv : prevEnemyLosHealth) {
                auto it = enemyNow.find(kv.first);
                float left = (it == enemyNow.end()) ? 0.0f : it->second;
                if (left < kv.second) enemyLost += kv.second - left;
            }
            ledgerOwnLost += ownLost;
            ledgerEnemyLost += enemyLost;
            ledgerFrames++;
            ledgerQuietFrames = 0;
            ledgerActive = true;
        } else if (ledgerActive) {
            ledgerQuietFrames++;
            if (ledgerQuietFrames >= 20) {
                if (ledgerFrames >= 3 &&
                    ledgerOwnLost + ledgerEnemyLost > 100.0f &&
                    frame - lastFightLedgerLogFrame >= 300) {
                    float ratio = ledgerEnemyLost / std::max(1.0f, ledgerOwnLost);
                    if (ratio < 0.8f) {
                        fightRetreatRatio += 0.04f;
                        calibratedCombatScale *= 0.97f;
                    } else if (ratio > 1.2f) {
                        fightRetreatRatio -= 0.02f;
                        calibratedCombatScale *= 1.025f;
                    }
                    fightRetreatRatio = std::clamp(fightRetreatRatio, 1.50f, 2.30f);
                    calibratedCombatScale = std::clamp(calibratedCombatScale, 0.80f, 1.25f);
                    lastFightLedgerLogFrame = frame;
                    char flbuf[240];
                    std::snprintf(flbuf, sizeof(flbuf),
                                  "fight ledger: ownHealthLost=%.0f enemyHealthLost=%.0f ratio=%.2f threshold=%.2f scale=%.2f",
                                  ledgerOwnLost, ledgerEnemyLost, ratio,
                                  fightRetreatRatio, calibratedCombatScale);
                    log(flbuf);
                }
                ledgerOwnLost = ledgerEnemyLost = 0.0f;
                ledgerFrames = 0;
                ledgerQuietFrames = 0;
                ledgerActive = false;
            }
        }
        if (frame - lastBuildCalibLogFrame >= 1800 && !measuredBuildSec.empty()) {
            lastBuildCalibLogFrame = frame;
            char bcbuf[150];
            std::snprintf(bcbuf, sizeof(bcbuf), "build calib: defs=%d",
                          int(measuredBuildSec.size()));
            log(bcbuf);
        }
        if (frame - lastUnitTrackLogFrame >= 1800 && !unitCombatExposure.empty()) {
            lastUnitTrackLogFrame = frame;
            int tracked = int(unitCombatExposure.size());
            int bestDef = -1, worstDef = -1;
            float bestF = 0.0f, worstF = 2.0f;
            for (const auto& kv : unitCombatExposure) {
                float f = unitTrackFactor(kv.first);
                if (f > bestF) { bestF = f; bestDef = kv.first; }
                if (f < worstF) { worstF = f; worstDef = kv.first; }
            }
            float hpSumAll = 0.0f, hpMaxAll = 0.0f;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || !u.isCombat) continue;
                hpSumAll += std::max(0.0f, u.health);
                hpMaxAll += std::max(1.0f, u.maxHealth);
            }
            float avgHp = hpMaxAll > 1.0f
                              ? std::clamp(hpSumAll / hpMaxAll, 0.0f, 1.0f) : 1.0f;
            char utb[210];
            std::snprintf(utb, sizeof(utb),
                          "unit track: defs=%d cal=%.2f best=%s:%.2f worst=%s:%.2f avgHp=%.2f",
                          tracked, calibratedCombatScale,
                          bestDef >= 0 ? defName(bestDef).c_str() : "-", bestF,
                          worstDef >= 0 ? defName(worstDef).c_str() : "-", worstF,
                          avgHp);
            log(utb);
        }
        prevOwnCombatHealth = std::move(ownNow);
        prevEnemyLosHealth = std::move(enemyNow);
        prevCombatDef = std::move(ownDefNow);
        (void)ownSum;
        (void)enemySum;
    }

    bool nearestAirPlantPos(float ux, float uz, float& ax, float& ay,
                            float& az) const {
        float bestD = 1e30f;
        const UnitInfo* best = nullptr;
        for (const UnitInfo& v : ownUnits) {
            if (v.beingBuilt) continue;
            if (v.def != airFactoryDef && v.def != advAirFactoryDef) continue;
            float d = dist2D(ux, uz, v.x, v.z);
            if (d < bestD) { bestD = d; best = &v; }
        }
        if (!best) return false;
        ax = best->x;
        az = best->z;
        ay = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, ax, az) : best->y;
        return true;
    }

    void runArmy(int nMex, int nFactory, int nCombat) {
        if (nCombat <= 0) {
            attacking = false;
            waveCommitted.clear();
            homeGuardIds.clear();
            stuckUnits.clear();
            prevAirIds.clear();
            squadByUnit.clear();
            squadIndexByUnit.clear();
            squadCountActive = 0;
            return;
        }
        updateSquads();
        // Track own aircraft losses: a strike that just lost planes pauses at
        // home for 30 s instead of feeding the next sortie into the same AA.
        {
            std::unordered_set<int> airNow;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                auto dit = defs.find(u.def);
                if (dit != defs.end() && dit->second.isAir) airNow.insert(u.id);
            }
            int airLost = 0;
            for (int id : prevAirIds)
                if (!airNow.count(id)) airLost++;
            if (airLost > 0) {
                airAbortUntilFrame = std::max(airAbortUntilFrame, frame + 900);
                if (frame - lastAirLossLogFrame >= 300) {
                    lastAirLossLogFrame = frame;
                    char albuf[160];
                    std::snprintf(albuf, sizeof(albuf),
                                  "air strike aborted: lost=%d -> hold at home for 30s",
                                  airLost);
                    log(albuf);
                }
            }
            prevAirIds = std::move(airNow);
        }
        if (frame % 300 == 0 && !waveCommitted.empty()) {
            std::unordered_set<int> alive;
            for (const UnitInfo& u : ownUnits)
                if (u.isCombat && !u.beingBuilt) alive.insert(u.id);
            for (auto it = waveCommitted.begin(); it != waveCommitted.end();) {
                if (alive.count(*it)) ++it;
                else it = waveCommitted.erase(it);
            }
        }
        if (frame % 1800 == 0 && !stuckUnits.empty()) {
            for (auto sit = stuckUnits.begin(); sit != stuckUnits.end();) {
                bool alive = false;
                for (const UnitInfo& u : ownUnits) {
                    if (u.id == sit->first && u.isCombat) { alive = true; break; }
                }
                if (alive) ++sit;
                else sit = stuckUnits.erase(sit);
            }
        }
        updateScoutTarget();

        // Nearest visible enemy to home; outer extractor hits are also tracked,
        // but the response is proportional: only an enemy that outweighs local
        // defenders (or reaches the core) recalls the whole main army.
        const EnemyInfo* homeThreat = nullptr;
        float homeThreatD = 1e30f;
        for (const EnemyInfo& e : enemies) {
            float d = dist2D(e.x, e.z, home[0], home[2]);
            if (d < homeThreatD) { homeThreatD = d; homeThreat = &e; }
        }
        const EnemyInfo* outerThreat = nullptr;
        float outerThreatD = 1e30f;
        struct OuterAsset { float x, z, reach2; };
        std::vector<OuterAsset> outerAssets;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt) continue;
            float reach = 0.0f;
            if (u.isExtractor) reach = 650.0f;
            else if (isConstructionUnit(u)) reach = 750.0f;
            else continue;
            float hx = u.x - home[0], hz = u.z - home[2];
            if (hx * hx + hz * hz <= 1200.0f * 1200.0f) continue;
            outerAssets.push_back({u.x, u.z, reach * reach});
        }
        if (!outerAssets.empty()) {
            for (const EnemyInfo& e : enemies) {
                if (e.isAir) continue;
                bool hitsOuterMex = false;
                for (const OuterAsset& a : outerAssets) {
                    float dx = a.x - e.x, dz = a.z - e.z;
                    if (dx * dx + dz * dz < a.reach2) {
                        hitsOuterMex = true; break;
                    }
                }
                if (!hitsOuterMex) continue;
                float d = dist2D(e.x, e.z, home[0], home[2]);
                if (d < outerThreatD) { outerThreatD = d; outerThreat = &e; }
            }
        }
        float defendRadius = (aggression == 0) ? 3600.0f : (aggression == 2 ? 2800.0f : 3000.0f);
        const EnemyInfo* threat = nullptr;
        float threatD = 1e30f;
        bool outerExtractorThreat = false;
        if (homeThreat && homeThreatD < defendRadius) {
            threat = homeThreat;
            threatD = homeThreatD;
        }
        // If the only home threat is a distant perimeter scout but an enemy
        // is actually attacking an outer extractor, answer the extractor raid
        // with local responders instead of chasing the scout.
        if (outerThreat && (!threat || threatD > 1500.0f)) {
            threat = outerThreat;
            threatD = outerThreatD;
            outerExtractorThreat = true;
        }
        bool anyThreat = (threat != nullptr && threatD < defendRadius);
        bool defend = false;
        bool localDefend = false;
        float localEnemyPower = 0.0f, localOwnPower = 0.0f;
        if (anyThreat && threat) {
            auto enemyP = [&](const EnemyInfo& e) -> float {
                float hpFrac = (e.maxHealth > 0.0f)
                                   ? std::clamp(e.health / e.maxHealth, 0.25f, 1.0f)
                                   : 1.0f;
                float healthF = 0.55f + 0.45f * hpFrac;
                auto dit = defs.find(e.def);
                if (dit == defs.end()) return std::max(10.0f, e.power) * 0.25f * healthF;
                const DefInfo& d = dit->second;
                return Military::combatPower(d, false, d.speed <= 1.0f) * healthF;
            };
            auto ownP = [&](const UnitInfo& u) -> float {
                float hpFrac = (u.maxHealth > 0.0f)
                                   ? std::clamp(u.health / u.maxHealth, 0.25f, 1.0f)
                                   : 1.0f;
                float healthF = 0.55f + 0.45f * hpFrac;
                auto dit = defs.find(u.def);
                if (dit == defs.end())
                    return 20.0f * healthF * calibratedCombatScale;
                return Military::combatPower(dit->second, false, false) *
                       healthF * calibratedCombatScale;
            };
            float refX = outerExtractorThreat ? threat->x : home[0];
            float refZ = outerExtractorThreat ? threat->z : home[2];
            int localEnemyUnits = 0;
            for (const EnemyInfo& e : enemies) {
                if (dist2D(e.x, e.z, refX, refZ) < 1800.0f ||
                    dist2D(e.x, e.z, home[0], home[2]) < 1600.0f) {
                    localEnemyPower += enemyP(e);
                    if (!e.isConstructor && !e.isExtractor) localEnemyUnits++;
                }
            }
            for (const UnitInfo& u : ownUnits) {
                if (u.isCombat && !u.beingBuilt &&
                    dist2D(u.x, u.z, refX, refZ) < 2200.0f)
                    localOwnPower += ownP(u);
                auto dit = defs.find(u.def);
                if (dit != defs.end() && !u.beingBuilt && dit->second.canAttack &&
                    dit->second.speed <= 1.0f &&
                    dist2D(u.x, u.z, refX, refZ) < 1000.0f)
                    localOwnPower += Military::combatPower(dit->second, false, true);
            }
            (void)enemyP;
            (void)ownP;
            float ratio = localEnemyPower / std::max(1.0f, localOwnPower);
            float baseD = dist2D(threat->x, threat->z, home[0], home[2]);
            float homeArrival = enemyArrivalTimeAt(home[0], home[2]);
            // Full recall only for a real attack group at the core or one
            // clearly outweighing local defenders. A lone raider/stray unit
            // is handled by local responders and never freezes the push.
            if (localEnemyPower > 400.0f && ratio > 1.25f) defend = true;
            if (baseD < 1000.0f && localEnemyPower > 180.0f && ratio > 0.90f)
                defend = true;
            if (localEnemyUnits >= 3 && baseD < 1500.0f && localEnemyPower >= 250.0f)
                defend = true;
            if (homeArrival < 6.0f && localEnemyPower >= 250.0f) defend = true;
            localDefend = !defend;
            int modeNow = defend ? 2 : (localDefend ? 1 : 0);
            if (modeNow == 2 && lastDefendMode != 2) coreEmergencyCount++;
            if (modeNow == 1 && lastDefendMode != 1) localRaidCount++;
            coreEmergencyActive = defend;
            if (modeNow != lastDefendMode ||
                frame - lastDefendLogFrame >= 600) {
                lastDefendMode = modeNow;
                lastDefendLogFrame = frame;
                char dbuf[220];
                std::snprintf(dbuf, sizeof(dbuf),
                              "defense dispatch: %s threat=%.0f enemyPower=%.0f localPower=%.0f arrival=%.0f",
                              defend ? "full" : "local", baseD,
                              localEnemyPower, localOwnPower,
                              enemyArrivalTimeAt(threat->x, threat->z));
                log(dbuf);
            }
        } else {
            lastDefendMode = 0;
        }

        // Form a squad at the rally point first; attack once it is big enough.
        // This replaces the old behaviour where every unit ran at the enemy
        // alone as soon as it left the factory (a trickle).
        int attackSize = 4 + nFactory + nMex / 8;
        // Superior commits to pushes a bit earlier.
        attackSize = std::max(2, (attackSize * 85) / 100);
        if (aggression == 0) attackSize = (attackSize * 5) / 4;
        else if (aggression == 2) attackSize = std::max(2, (attackSize * 3) / 4);

        // Remember the enemy's recent peak field army rather than only what
        // happens to be visible now. A group hidden in fog is still a group;
        // the peak decays over two minutes so a destroyed army stops holding
        // the main push back forever. Static guns count at half weight because
        // they cannot walk out and meet us.
        auto combatPowerOf = [&](const DefInfo& d, float hpFrac, bool staticBonus) -> float {
            float healthF = 0.55f + 0.45f * std::clamp(hpFrac, 0.25f, 1.0f);
            float p = Military::combatPower(d, false, staticBonus) * healthF;
            if (d.speed <= 1.0f) p *= 0.50f;
            return p;
        };
        float ownFieldPower = 0.0f;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || !u.isCombat) continue;
            auto dit = defs.find(u.def);
            if (dit == defs.end()) continue;
            float hpFrac = (u.maxHealth > 0.0f)
                               ? u.health / u.maxHealth : 1.0f;
            ownFieldPower += combatPowerOf(dit->second, hpFrac, false) *
                             calibratedCombatScale;
        }
        float visibleEnemyPower = 0.0f;
        for (const EnemyInfo& e : enemies) {
            if (e.radarOnly || e.isEconomy || e.isConstructor || e.isExtractor)
                continue;
            auto dit = defs.find(e.def);
            if (dit == defs.end()) continue;
            const DefInfo& d = dit->second;
            if (!d.canAttack && !e.isAir) continue;
            float hpFrac = (e.maxHealth > 0.0f)
                               ? e.health / e.maxHealth : 1.0f;
            visibleEnemyPower += combatPowerOf(d, hpFrac, d.speed <= 1.0f);
        }
        if (enemyPeakCombatFrame < 0) enemyPeakCombatFrame = frame;
        int peakDt = std::max(0, frame - enemyPeakCombatFrame);
        if (peakDt > 0) {
            enemyPeakCombatPower *= std::pow(0.5f, float(peakDt) / (30.0f * 120.0f));
            if (enemyPeakCombatPower < 20.0f) enemyPeakCombatPower = 0.0f;
        }
        enemyPeakCombatFrame = frame;
        if (visibleEnemyPower > enemyPeakCombatPower)
            enemyPeakCombatPower = visibleEnemyPower;

        bool mainOutmassed = false;
        if (defend) {
            attacking = false;
            waveCommitted.clear();
            outmassedHoldStartFrame = -1;
        } else if (!attacking) {
            float enemyRef = enemyPeakCombatPower;
            float ratioNow = (enemyRef > 150.0f)
                                 ? ownFieldPower / enemyRef : 1.0f;
            float needRatio = (frame < lossCautionUntilFrame) ? 0.86f : 0.72f;
            if (enemyRef > 150.0f && ratioNow < needRatio) {
                if (outmassedHoldStartFrame < 0)
                    outmassedHoldStartFrame = frame;
                // Holding is bounded: after two minutes, lash out anyway so
                // the enemy cannot keep scaling unanswered forever.
                if (frame - outmassedHoldStartFrame < 3600)
                    mainOutmassed = true;
            } else if (outmassedHoldStartFrame >= 0 && ratioNow >= needRatio) {
                outmassedHoldStartFrame = -1;
            }
            if (frame >= regroupUntilFrame && nCombat >= attackSize &&
                !mainOutmassed) {
                attacking = true;
                outmassedHoldStartFrame = -1;
            }
            if (frame - lastMassingLogFrame >= 300 &&
                (mainOutmassed ||
                 (frame >= regroupUntilFrame && nCombat < attackSize))) {
                lastMassingLogFrame = frame;
                char mabuf[210];
                std::snprintf(mabuf, sizeof(mabuf),
                              "massing: ownPower=%.0f enemyPeak=%.0f ratio=%.2f units=%d need=%d hold=%d caution=%d",
                              ownFieldPower, enemyPeakCombatPower, ratioNow,
                              nCombat, attackSize, int(mainOutmassed),
                              int(frame < lossCautionUntilFrame));
                log(mabuf);
            }
        } else if (nCombat * 2 < attackSize) {
            attacking = false; // mauled: fall back and regroup as one squad
            regroupUntilFrame = frame + 600;
            retreatOrderFrame = frame;
            lossCautionUntilFrame = frame + 1800;
            waveCommitted.clear();
        }
        if (!attacking && !defend && frame >= regroupUntilFrame)
            waveCommitted.clear();
        if (attacking && !wasAttackingPrevious) attackLaunchCount++;
        wasAttackingPrevious = attacking;
        updateSquadStates(defend, attacking);

        // Forward staging point: the army forms and regroups at the map-based
        // front anchor (center/choke/ally front), not at home, once it has a
        // small group or an attack is underway. A squad that just lost a fight
        // falls back behind the nearest rearward own tower/rally instead of
        // staging toward the enemy it just fled.
        bool retreating = !attacking && !defend && frame < regroupUntilFrame;
        float stageX = (frontAnchorValid && (attacking || nCombat >= 4))
                           ? frontAnchor[0] : rally[0];
        float stageZ = (frontAnchorValid && (attacking || nCombat >= 4))
                           ? frontAnchor[1] : rally[2];
        if (retreating) {
            float acx = 0.0f, acz = 0.0f;
            int acn = 0;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                acx += u.x; acz += u.z; acn++;
            }
            if (acn > 0) { acx /= float(acn); acz /= float(acn); }
            float armyHomeD = dist2D(acx, acz, home[0], home[2]);
            const UnitInfo* fallbackTower = nullptr;
            float bestFallback = 1e30f;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || !isCombatDefense(u)) continue;
                float towerHomeD = dist2D(u.x, u.z, home[0], home[2]);
                float towerEnemyD = dist2D(u.x, u.z, enemyBase[0], enemyBase[2]);
                float armyEnemyD = dist2D(acx, acz, enemyBase[0], enemyBase[2]);
                // Prefer a gun that is between us and home, or at least not
                // further forward than the army."
                bool rearward = towerHomeD < armyHomeD - 60.0f ||
                                towerEnemyD > armyEnemyD - 60.0f;
                if (!rearward) continue;
                float d = dist2D(u.x, u.z, acx, acz) + towerHomeD * 0.30f;
                if (d < bestFallback) { bestFallback = d; fallbackTower = &u; }
            }
            if (fallbackTower) {
                stageX = fallbackTower->x; stageZ = fallbackTower->z;
            } else {
                stageX = home[0]; stageZ = home[2];
            }
            if (frame - lastRetreatLogFrame >= 300) {
                lastRetreatLogFrame = frame;
                char rbuf[200];
                std::snprintf(rbuf, sizeof(rbuf),
                              "retreat: regroup at (%.0f,%.0f) tower=%d units=%d enemyPeak=%.0f own=%.0f",
                              stageX, stageZ, int(fallbackTower != nullptr),
                              nCombat, enemyPeakCombatPower, ownFieldPower);
                log(rbuf);
            }
        }
        float stageY = (cb->Map_getElevationAt
                            ? cb->Map_getElevationAt(aiId, stageX, stageZ)
                            : ((frontAnchorValid && (attacking || nCombat >= 4))
                                   ? frontAnchor[2] : rally[1]));

        // Home guard: keep a small reserve near the base while the main army
        // attacks, so an undefended base does not fall to a raid. When enemies
        // come near, the guard set is released and everyone defends together.
        std::unordered_set<int> allyDefIds;
        const EnemyInfo* allyThreat = nullptr;
        int guardTargetId = -1;
        float guardX = home[0], guardZ = home[2];
        if (!attacking || defend) {
            homeGuardIds.clear();
        } else {
            for (auto git = homeGuardIds.begin(); git != homeGuardIds.end();) {
                bool alive = false;
                for (const UnitInfo& u : ownUnits) {
                    if (u.id == *git && u.isCombat && !u.beingBuilt) { alive = true; break; }
                }
                if (alive) ++git;
                else git = homeGuardIds.erase(git);
            }
            int surplus = nCombat - attackSize;
            int wantGuard = 0;
            if (surplus >= 1) {
                wantGuard = 1;
                if (surplus >= 4) wantGuard = 2;
                if (surplus >= 8) wantGuard = 3;
                if (surplus >= 14) wantGuard = 4;
                if (aggression == 0) wantGuard = std::min(4, wantGuard + 1);
                wantGuard = std::min(wantGuard, surplus);
            }
            const UnitInfo* guardTarget = nullptr;
            float bestGuardD = 1e30f;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt || u.isMobileBuilder || !u.isFactory) continue;
                float d = dist2D(u.x, u.z, home[0], home[2]);
                if (d < bestGuardD) { bestGuardD = d; guardTarget = &u; }
            }
            if (!guardTarget) {
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt || !isCommanderDef(u.def)) continue;
                    guardTarget = &u;
                    break;
                }
            }
            if (!guardTarget) {
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt || u.isMobileBuilder) continue;
                    guardTarget = &u;
                    break;
                }
            }
            if (guardTarget) {
                guardTargetId = guardTarget->id;
                guardX = guardTarget->x;
                guardZ = guardTarget->z;
            }
            if (!guardTarget || wantGuard <= 0) {
                homeGuardIds.clear();
            } else {
                while (int(homeGuardIds.size()) > wantGuard) {
                    homeGuardIds.erase(homeGuardIds.begin());
                }
                if (int(homeGuardIds.size()) < wantGuard) {
                    std::vector<const UnitInfo*> cands;
                    for (const UnitInfo& u : ownUnits) {
                        if (!u.isCombat || u.beingBuilt) continue;
                        if (homeGuardIds.count(u.id) || builderEscorts.count(u.id)) continue;
                        cands.push_back(&u);
                    }
                    std::sort(cands.begin(), cands.end(),
                              [&](const UnitInfo* a, const UnitInfo* b) {
                        float da = dist2D(a->x, a->z, guardX, guardZ);
                        float db = dist2D(b->x, b->z, guardX, guardZ);
                        if (!std::isfinite(da)) da = 1e30f;
                        if (!std::isfinite(db)) db = 1e30f;
                        if (da != db) return da < db;
                        auto ad = defs.find(a->def);
                        auto bd = defs.find(b->def);
                        float ca = ad == defs.end() ? 0.0f : ad->second.costMetal;
                        float cb = bd == defs.end() ? 0.0f : bd->second.costMetal;
                        if (ca != cb) return ca < cb;
                        return a->id < b->id;
                    });
                    for (const UnitInfo* c : cands) {
                        if (int(homeGuardIds.size()) >= wantGuard) break;
                        homeGuardIds.insert(c->id);
                        waveCommitted.erase(c->id);
                    }
                }
            }
        }

        // Allied support: when our own base is quiet and the main wave is not
        // attacking, send a small nearby element to help an ally structure
        // under visible ground attack within reasonable distance.
        if (!anyThreat && !defend && !attacking && nCombat >= 2 &&
            !allyStructures.empty()) {
            float bestAllyD = 1e30f;
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly || e.isAir || e.isEconomy ||
                    e.isConstructor || e.isExtractor)
                    continue;
                float dHome = dist2D(e.x, e.z, home[0], home[2]);
                if (dHome > 4200.0f) continue;
                bool nearAlly = false;
                for (const auto& sp : allyStructures) {
                    if (dist2D(e.x, e.z, sp.first, sp.second) < 750.0f) {
                        nearAlly = true; break;
                    }
                }
                if (nearAlly && dHome < bestAllyD) {
                    bestAllyD = dHome;
                    allyThreat = &e;
                }
            }
            if (allyThreat) {
                int maxResp = std::clamp(nCombat / 2, 1, 4);
                std::vector<const UnitInfo*> cands;
                for (const UnitInfo& u : ownUnits) {
                    if (!u.isCombat || u.beingBuilt) continue;
                    if (builderEscorts.count(u.id)) continue;
                    if (u.maxHealth > 0.0f && u.health < u.maxHealth * 0.25f) continue;
                    cands.push_back(&u);
                }
                std::sort(cands.begin(), cands.end(),
                          [&](const UnitInfo* a, const UnitInfo* b) {
                    float da = dist2D(a->x, a->z, allyThreat->x, allyThreat->z);
                    float db = dist2D(b->x, b->z, allyThreat->x, allyThreat->z);
                    if (!std::isfinite(da)) da = 1e30f;
                    if (!std::isfinite(db)) db = 1e30f;
                    if (da != db) return da < db;
                    return a->id < b->id;
                });
                for (const UnitInfo* c : cands) {
                    if (int(allyDefIds.size()) >= maxResp) break;
                    allyDefIds.insert(c->id);
                    waveCommitted.erase(c->id);
                }
                if (allyDefIds.empty()) allyThreat = nullptr;
                if (allyThreat && frame - lastAllyDefenseLogFrame >= 600) {
                    lastAllyDefenseLogFrame = frame;
                    char alybuf[210];
                    std::snprintf(alybuf, sizeof(alybuf),
                                  "ally defense: ally structure under attack at (%.0f,%.0f) responders=%d enemyPower=%.0f",
                                  allyThreat->x, allyThreat->z,
                                  int(allyDefIds.size()),
                                  std::max(0.0f, allyThreat->power));
                    log(alybuf);
                }
            }
        }

        // Local responders: keep the main push alive and send only the home
        // guard plus the nearest enough units to handle a bounded raid.
        std::unordered_set<int> localDefIds;
        if (localDefend && threat) {
            auto responderPower = [&](const UnitInfo& u) -> float {
                float hpFrac = (u.maxHealth > 0.0f)
                                   ? std::clamp(u.health / u.maxHealth, 0.25f, 1.0f)
                                   : 1.0f;
                float healthF = 0.55f + 0.45f * hpFrac;
                auto dit = defs.find(u.def);
                if (dit == defs.end()) return 20.0f * healthF;
                return Military::combatPower(dit->second, false, false) * healthF;
            };
            float needPower = localEnemyPower * 1.15f;
            float gotPower = 0.0f;
            int cap = attacking ? std::max(2, nCombat / 2) : std::max(1, nCombat);
            cap = std::min(cap, std::max(1, nCombat));
            cap = std::max(cap, std::min(std::max(1, nCombat),
                                         int(homeGuardIds.size())));
            auto addResponder = [&](const UnitInfo& u) -> bool {
                if (int(localDefIds.size()) >= cap) return false;
                if (localDefIds.insert(u.id).second) {
                    gotPower += responderPower(u);
                    waveCommitted.erase(u.id);
                }
                return gotPower < needPower;
            };
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                if (!homeGuardIds.count(u.id)) continue;
                addResponder(u);
            }
            if (gotPower < needPower) {
                std::vector<const UnitInfo*> cands;
                for (const UnitInfo& u : ownUnits) {
                    if (!u.isCombat || u.beingBuilt) continue;
                    if ((localDefIds.count(u.id) || allyDefIds.count(u.id)) || builderEscorts.count(u.id)) continue;
                    if (u.maxHealth > 0.0f && u.health < u.maxHealth * 0.25f) continue;
                    cands.push_back(&u);
                }
                std::sort(cands.begin(), cands.end(),
                          [&](const UnitInfo* a, const UnitInfo* b) {
                    float da = dist2D(a->x, a->z, threat->x, threat->z);
                    float db = dist2D(b->x, b->z, threat->x, threat->z);
                    if (!std::isfinite(da)) da = 1e30f;
                    if (!std::isfinite(db)) db = 1e30f;
                    if (attacking && waveCommitted.count(a->id)) da += 1500.0f;
                    if (attacking && waveCommitted.count(b->id)) db += 1500.0f;
                    if (da != db) return da < db;
                    return a->id < b->id;
                });
                for (const UnitInfo* c : cands) {
                    if (!addResponder(*c)) break;
                }
            }
            if (frame - lastDefendLogFrame >= 600) {
                lastDefendLogFrame = frame;
                char rbuf[200];
                std::snprintf(rbuf, sizeof(rbuf),
                              "defense dispatch: local responders=%d power=%.0f/%.0f",
                              int(localDefIds.size()), gotPower, needPower);
                log(rbuf);
            }
        }

        float ax = 0.0f, az = 0.0f;
        int armyCount = 0;
        for (const UnitInfo& u : ownUnits) {
            if (u.isCombat && !u.beingBuilt) {
                if (homeGuardIds.count(u.id) || (localDefIds.count(u.id) || allyDefIds.count(u.id)) ||
                    builderEscorts.count(u.id))
                    continue;
                ax += u.x; az += u.z; armyCount++;
            }
        }
        if (armyCount > 0) { ax /= float(armyCount); az /= float(armyCount); }

        // Simple fight assessment: if the visible enemy force near our squad
        // clearly outweighs it, do not throw the squad away; fall
        // back to the rally point and regroup.
        if (attacking && !defend && armyCount > 0) {
            // Matchup-aware fight estimate from discovered unit stats instead
            // of raw metal cost: split ground power, anti-air and enemy air,
            // count static defences at a small bonus, and discount damaged
            // units. Ground power also covers enemy air that survives our AA.
            float enemyGround = 0.0f, enemyAirPower = 0.0f;
            float ownGround = 0.0f, ownAA = 0.0f;
            for (const EnemyInfo& e : enemies) {
                if (dist2D(e.x, e.z, ax, az) >= 2200.0f) continue;
                float hpFrac = (e.maxHealth > 0.0f)
                                   ? std::clamp(e.health / e.maxHealth, 0.25f, 1.0f)
                                   : 1.0f;
                float healthF = 0.55f + 0.45f * hpFrac;
                auto dit = defs.find(e.def);
                if (dit == defs.end()) {
                    enemyGround += std::max(10.0f, e.power) * healthF;
                    continue;
                }
                const DefInfo& d = dit->second;
                bool staticDef = d.speed <= 1.0f;
                float gp = Military::combatPower(d, false, staticDef);
                if (e.isAir) enemyAirPower += gp * healthF;
                else enemyGround += gp * healthF;
            }
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                if (homeGuardIds.count(u.id) || (localDefIds.count(u.id) || allyDefIds.count(u.id)) ||
                    builderEscorts.count(u.id))
                    continue;
                if (dist2D(u.x, u.z, ax, az) >= 2200.0f) continue;
                float hpFrac = (u.maxHealth > 0.0f)
                                   ? std::clamp(u.health / u.maxHealth, 0.25f, 1.0f)
                                   : 1.0f;
                float healthF = 0.55f + 0.45f * hpFrac;
                auto dit = defs.find(u.def);
                if (dit == defs.end()) {
                    ownGround += std::max(10.0f, 50.0f) * healthF;
                    continue;
                }
                const DefInfo& d = dit->second;
                ownGround += Military::combatPower(d, false, false) * healthF;
                ownAA += Military::combatPower(d, true, false) * healthF;
            }
            float enemyAirLeft = std::max(0.0f, enemyAirPower - ownAA * 0.85f);
            float ownPower = ownGround * calibratedCombatScale;
            float enemyPower = enemyGround + enemyAirLeft * 0.9f;
            if (enemyPower > ownPower * fightRetreatRatio) {
                if (frame - lastFightEstimateLogFrame >= 300) {
                    lastFightEstimateLogFrame = frame;
                    char fbuf[220];
                    std::snprintf(fbuf, sizeof(fbuf),
                                  "fight estimate: own=%.0f enemy=%.0f ground=%.0f air=%.0f ourAA=%.0f cal=%.2f -> fall back",
                                  ownPower, enemyPower, enemyGround, enemyAirPower,
                                  ownAA, calibratedCombatScale);
                    log(fbuf);
                }
                attacking = false;
                regroupUntilFrame = frame + 600;
                retreatOrderFrame = frame;
                waveCommitted.clear();
            }
        }

        // When no enemy is visible, search the map: one or two fast raiders
        // scout ahead while the main army moves/patrols between waypoints.
        // When enemies are fighting us but we still lack fresh economy intel,
        // a single fast raider makes a recon trip to an unobserved enemy-half
        // metal spot so raids and air strikes know where to hit.
        bool scouting = enemies.empty();
        bool reconScout = false;
        float sx = enemyBase[0], sy = enemyBase[1], sz = enemyBase[2];
        if (!scouting && !defend && !attacking && !mainOutmassed && nCombat >= 2 &&
            frame >= 900) {
            bool haveFreshEco = false;
            for (const EnemyInfo& e : enemies) {
                if (isStaticEconomyDef(e.def)) { haveFreshEco = true; break; }
            }
            if (!haveFreshEco) {
                for (const EnemyStructureMemory& m : enemyStructureMemory) {
                    if (frame - m.frame <= 1800 && isStaticEconomyDef(m.defId)) {
                        haveFreshEco = true; break;
                    }
                }
            }
            if (haveFreshEco) reconScoutUntilFrame = 0;
            if (!haveFreshEco && frame >= reconScoutUntilFrame &&
                frame - lastReconScoutFrame >= 600) {
                int bestSi = -1;
                float bestScore = 1e30f;
                int ns = int(metalSpotsByHome.size());
                for (int si = 0; si < ns; ++si) {
                    int idx = metalSpotsByHome[size_t(si)];
                    float px = spotX(idx), pz = spotZ(idx);
                    if (dist2D(px, pz, enemyBase[0], enemyBase[2]) >=
                        dist2D(px, pz, home[0], home[2]))
                        continue;
                    bool ownHere = false;
                    for (const UnitInfo& u : ownUnits) {
                        if (!u.beingBuilt && u.isExtractor &&
                            dist2D(u.x, u.z, px, pz) < 180.0f) {
                            ownHere = true; break;
                        }
                    }
                    if (ownHere) continue;
                    if (losMapCache.valid && sampleVisionMap(losMapCache, px, pz)) {
                        if (idx >= 0 && idx < int(metalSpotReconFrame.size()))
                            metalSpotReconFrame[size_t(idx)] = frame;
                        continue;
                    }
                    int lastSeen = (idx >= 0 && idx < int(metalSpotReconFrame.size()))
                                       ? metalSpotReconFrame[size_t(idx)] : -100000;
                    if (frame - lastSeen < 1800) continue;
                    float score = dist2D(home[0], home[2], px, pz) +
                                  dist2D(enemyBase[0], enemyBase[2], px, pz) * 0.25f +
                                  std::min(900.0f, threatAt(px, pz) * 0.35f);
                    if (score < bestScore) { bestScore = score; bestSi = si; }
                }
                if (bestSi >= 0) {
                    int idx = metalSpotsByHome[size_t(bestSi)];
                    reconScoutX = spotX(idx); reconScoutZ = spotZ(idx);
                    reconScoutUntilFrame = frame + 1200;
                    lastReconScoutFrame = frame;
                    if (idx >= 0 && idx < int(metalSpotReconFrame.size()))
                        metalSpotReconFrame[size_t(idx)] = frame;
                }
            }
            if (frame < reconScoutUntilFrame) {
                bool arrived = false;
                for (const UnitInfo& u : ownUnits) {
                    if (!u.isCombat || u.beingBuilt) continue;
                    if (dist2D(u.x, u.z, reconScoutX, reconScoutZ) < 420.0f) {
                        arrived = true; break;
                    }
                }
                if (arrived) reconScoutUntilFrame = 0;
                else reconScout = true;
            }
        }
        if (reconScout) {
            sx = reconScoutX; sz = reconScoutZ;
            sy = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, sx, sz) : home[1];
            if (frame - lastScoutMemoryLogFrame >= 600) {
                lastScoutMemoryLogFrame = frame;
                char smbuf[170];
                std::snprintf(smbuf, sizeof(smbuf),
                              "scout target: recon spot at (%.0f,%.0f)", sx, sz);
                log(smbuf);
            }
        } else if (!scoutPoints.empty()) {
            if (scoutIdx >= scoutPoints.size()) scoutIdx = 0;
            sx = scoutPoints[scoutIdx].first;
            sz = scoutPoints[scoutIdx].second;
            sy = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, sx, sz) : home[1];
        }
        if (scouting) {
            const EnemyStructureMemory* mem = bestRememberedEnemyStructure(home[0], home[2]);
            if (mem) {
                sx = mem->x; sz = mem->z;
                sy = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, sx, sz) : home[1];
                if (frame - lastScoutMemoryLogFrame >= 600) {
                    lastScoutMemoryLogFrame = frame;
                    char smbuf[180];
                    std::snprintf(smbuf, sizeof(smbuf),
                                  "scout target: remembered %s at (%.0f,%.0f)",
                                  defName(mem->defId).c_str(), sx, sz);
                    log(smbuf);
                }
            }
        }
        std::vector<int> scoutIds;
        if (scouting || reconScout) {
            std::vector<const UnitInfo*> candidates;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                if (homeGuardIds.count(u.id) || (localDefIds.count(u.id) || allyDefIds.count(u.id)) ||
                    builderEscorts.count(u.id))
                    continue;
                if (u.maxHealth > 0.0f && u.health < u.maxHealth * 0.40f) continue;
                candidates.push_back(&u);
            }
            auto speedOf = [&](const UnitInfo* u) {
                auto it = defs.find(u->def);
                return it == defs.end() ? 0.0f : it->second.speed;
            };
            auto costOf = [&](const UnitInfo* u) {
                auto it = defs.find(u->def);
                return it == defs.end() ? 0.0f : it->second.costMetal;
            };
            std::sort(candidates.begin(), candidates.end(), [&](const UnitInfo* a, const UnitInfo* b) {
                bool ra = (a->role == UnitRole::Raider || a->role == UnitRole::Scout);
                bool rb = (b->role == UnitRole::Raider || b->role == UnitRole::Scout);
                if (ra != rb) return ra;
                float sa = speedOf(a), sb = speedOf(b);
                if (!std::isfinite(sa)) sa = 0.0f;
                if (!std::isfinite(sb)) sb = 0.0f;
                if (sa != sb) return sa > sb;
                float ca = costOf(a), cb_ = costOf(b);
                if (ca != cb_) return ca < cb_;
                return a->id < b->id;
            });
            int maxScouts = reconScout ? 1 : ((nCombat >= 8) ? 2 : 1);
            for (int i = 0; i < int(candidates.size()) && i < maxScouts; ++i) {
                scoutIds.push_back(candidates[i]->id);
            }
        }

        // Raid group: raider packs hit the enemy economy even while the main
        // army is gathering or outmassed. Targets are static economy
        // structures (visible or remembered) with the best value per danger;
        // mobile support/resurrect bots are not chase targets. When nothing
        // of theirs is known yet, the nearest metal spot on their half is the
        // blind raid objective instead of a random map waypoint.
        std::vector<int> raidIds;
        float rtx = sx, rty = sy, rtz = sz;
        bool raiding = false;
        bool raidWindow = false;
        int maxRaids = 0;
        if (!defend && !scouting) {
            if (attacking) {
                raidWindow = nCombat >= std::max(attackSize + 2, 8);
                maxRaids = std::clamp(nCombat / 12, 1, 8);
                if (enemyEcoHeavy) maxRaids = std::min(10, maxRaids + 2);
                if (nCombat - maxRaids < attackSize)
                    maxRaids = std::max(0, nCombat - attackSize);
            } else if (frame >= 1800 && nCombat >= 4 && mainOutmassed) {
                // Outmassed main army holds for mass; a small fast pack
                // pressures their economy meanwhile instead of idling.
                int reserve = std::max(2, attackSize / 2);
                maxRaids = std::clamp(nCombat / 6, 1, 4);
                if (nCombat - maxRaids < reserve)
                    maxRaids = std::max(0, nCombat - reserve);
                raidWindow = maxRaids > 0;
            } else if (frame >= 3600 && nCombat >= attackSize + 2 &&
                       nCombat >= 6) {
                maxRaids = std::clamp(nCombat / 10, 1, 3);
                if (nCombat - maxRaids < attackSize)
                    maxRaids = std::max(0, nCombat - attackSize);
                raidWindow = maxRaids > 0;
            }
        }
        if (raidWindow && maxRaids > 0) {
            std::vector<const UnitInfo*> candidates;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                if (homeGuardIds.count(u.id) || localDefIds.count(u.id) ||
                    allyDefIds.count(u.id) || builderEscorts.count(u.id))
                    continue;
                if (std::find(scoutIds.begin(), scoutIds.end(), u.id) != scoutIds.end())
                    continue;
                if (u.maxHealth > 0.0f && u.health < u.maxHealth * 0.45f) continue;
                candidates.push_back(&u);
            }
            auto speedOf = [&](const UnitInfo* u) {
                auto it = defs.find(u->def);
                return it == defs.end() ? 0.0f : it->second.speed;
            };
            auto costOf = [&](const UnitInfo* u) {
                auto it = defs.find(u->def);
                return it == defs.end() ? 0.0f : it->second.costMetal;
            };
            std::sort(candidates.begin(), candidates.end(), [&](const UnitInfo* a, const UnitInfo* b) {
                bool ra = (a->role == UnitRole::Raider || a->role == UnitRole::Scout);
                bool rb = (b->role == UnitRole::Raider || b->role == UnitRole::Scout);
                if (ra != rb) return ra;
                float sa = speedOf(a), sb = speedOf(b);
                if (!std::isfinite(sa)) sa = 0.0f;
                if (!std::isfinite(sb)) sb = 0.0f;
                if (sa != sb) return sa > sb;
                float ca = costOf(a), cb_ = costOf(b);
                if (ca != cb_) return ca < cb_;
                return a->id < b->id;
            });
            for (int i = 0; i < int(candidates.size()) && i < maxRaids; ++i)
                raidIds.push_back(candidates[i]->id);
            if (!raidIds.empty()) {
                float rcx = 0.0f, rcz = 0.0f;
                int rc = 0;
                for (const UnitInfo& u : ownUnits) {
                    if (std::find(raidIds.begin(), raidIds.end(), u.id) == raidIds.end()) continue;
                    rcx += u.x; rcz += u.z; rc++;
                }
                if (rc > 0) { rcx /= float(rc); rcz /= float(rc); }

                auto goalStillKnown = [&]() -> bool {
                    if (raidGoalId < 0) return true;
                    for (const EnemyInfo& e : enemies)
                        if (e.id == raidGoalId) return true;
                    for (const EnemyStructureMemory& m : enemyStructureMemory)
                        if (m.id == raidGoalId && frame - m.frame <= 4200) return true;
                    return false;
                };
                bool refreshGoal = !raidGoalValid ||
                                   frame - raidGoalFrame >= 900 ||
                                   (rc > 0 && dist2D(rcx, rcz, raidGoalX, raidGoalZ) < 230.0f) ||
                                   (raidGoalId >= 0 && !goalStillKnown());
                if (!refreshGoal) {
                    rtx = raidGoalX; rty = raidGoalY; rtz = raidGoalZ;
                } else {
                    auto isStaticEcoDef = [&](int defId) -> bool {
                        return isStaticEconomyDef(defId);
                    };
                    auto raidValue = [&](int defId, bool fromMemory) -> float {
                        return staticEconomyValue(defId, fromMemory);
                    };
                    std::vector<int> raidNearIds;
                    auto raidDangerAt = [&](float tx0, float tz0) -> float {
                        float danger = 0.0f;
                        enemyGrid.query(tx0, tz0, 950.0f, raidNearIds);
                        for (int oi : raidNearIds) {
                            if (oi < 0 || oi >= int(enemies.size())) continue;
                            const EnemyInfo& o = enemies[size_t(oi)];
                            if (o.radarOnly || o.isEconomy || o.isConstructor ||
                                o.isExtractor)
                                continue;
                            if (dist2D(tx0, tz0, o.x, o.z) > 950.0f) continue;
                            auto od = defs.find(o.def);
                            if (od == defs.end() || !od->second.canAttack) continue;
                            float w = 240.0f + std::min(500.0f, o.power * 0.45f);
                            if (od->second.speed <= 1.0f) w += 320.0f;
                            danger += w;
                        }
                        for (const EnemyStructureMemory& ms : enemyStructureMemory) {
                            if (frame - ms.frame > 2400) continue;
                            if (dist2D(tx0, tz0, ms.x, ms.z) > 950.0f) continue;
                            auto md = defs.find(ms.defId);
                            if (md == defs.end() || !md->second.canAttack) continue;
                            float w = 300.0f + std::min(500.0f, md->second.costMetal * 0.35f);
                            if (md->second.speed <= 1.0f) w += 260.0f;
                            danger += w;
                        }
                        danger += std::min(1800.0f, threatAt(tx0, tz0) * 0.35f);
                        float mxx = (rcx + tx0) * 0.5f;
                        float mzz = (rcz + tz0) * 0.5f;
                        danger += std::min(900.0f, threatAt(mxx, mzz) * 0.25f);
                        return danger;
                    };
                    struct RaidCandidate {
                        float x = 0.0f, z = 0.0f;
                        int id = -1;
                        int def = -1;
                        float value = 0.0f;
                        float score = 1e30f;
                        float danger = 0.0f;
                        bool blind = false;
                    };
                    RaidCandidate best;
                    auto considerRaid = [&](float tx0, float tz0, int id, int def,
                                            float value, bool fromMemory, int age) {
                        if (value <= 0.0f) return;
                        float danger = raidDangerAt(tx0, tz0);
                        float dist = dist2D(rcx, rcz, tx0, tz0);
                        float valBonus = std::min(2400.0f, value * 2.2f);
                        float agePenalty = fromMemory
                                               ? std::min(700.0f, float(age) * 0.14f)
                                               : 0.0f;
                        float score = dist * 0.85f + danger * 0.90f +
                                      agePenalty - valBonus;
                        if (score < best.score) {
                            best.x = tx0; best.z = tz0; best.id = id; best.def = def;
                            best.value = value; best.danger = danger;
                            best.score = score; best.blind = false;
                        }
                    };
                    std::unordered_set<int> visEnemyIds;
                    for (const EnemyInfo& e : enemies) {
                        visEnemyIds.insert(e.id);
                        if (!isStaticEcoDef(e.def)) continue;
                        if (e.radarOnly && e.isConstructor) continue;
                        float val = raidValue(e.def, false) * (e.radarOnly ? 0.80f : 1.0f);
                        considerRaid(e.x, e.z, e.id, e.def, val, false, 0);
                    }
                    for (const EnemyStructureMemory& ms : enemyStructureMemory) {
                        if (visEnemyIds.count(ms.id)) continue;
                        int age = frame - ms.frame;
                        if (age < 0 || age > 4200) continue;
                        if (!isStaticEcoDef(ms.defId)) continue;
                        float val = raidValue(ms.defId, true) *
                                    (1.0f - std::min(0.45f, float(age) / 4200.0f * 0.5f));
                        considerRaid(ms.x, ms.z, ms.id, ms.defId, val, true, age);
                    }
                    bool haveKnown = best.def >= 0;
                    if (!haveKnown) {
                        // Nothing of theirs is known yet: the nearest metal spot
                        // on their half is a real economy objective, not a chase.
                        int ns = int(metalSpots.size() / 2);
                        for (int idx = 0; idx < ns; ++idx) {
                            float sx0 = spotX(idx), sz0 = spotZ(idx);
                            if (dist2D(sx0, sz0, enemyBase[0], enemyBase[2]) >=
                                dist2D(sx0, sz0, home[0], home[2]))
                                continue;
                            bool ownHere = false;
                            for (const UnitInfo& u : ownUnits) {
                                if (!u.beingBuilt && u.isExtractor &&
                                    dist2D(u.x, u.z, sx0, sz0) < 180.0f) {
                                    ownHere = true; break;
                                }
                            }
                            if (ownHere) continue;
                            float danger = raidDangerAt(sx0, sz0) * 0.70f +
                                           std::min(1200.0f, threatAt(sx0, sz0) * 0.20f);
                            float score = dist2D(rcx, rcz, sx0, sz0) +
                                          danger - 180.0f;
                            if (score < best.score) {
                                best.x = sx0; best.z = sz0; best.id = -1;
                                best.def = mexDef; best.value = 120.0f;
                                best.danger = danger; best.score = score;
                                best.blind = true;
                            }
                        }
                    }
                    if (best.def >= 0 || best.blind) {
                        rtx = best.x; rtz = best.z;
                        rty = cb->Map_getElevationAt
                                  ? cb->Map_getElevationAt(aiId, rtx, rtz) : 50.0f;
                        raidGoalX = rtx; raidGoalY = rty; raidGoalZ = rtz;
                        raidGoalId = best.id; raidGoalDef = best.def;
                        raidGoalValid = true; raidGoalFrame = frame;
                        if (frame - lastRaidChoiceLogFrame >= 600 ||
                            best.blind) {
                            lastRaidChoiceLogFrame = frame;
                            char rcbuf[230];
                            std::snprintf(rcbuf, sizeof(rcbuf),
                                          "raid target: %s %s at (%.0f,%.0f) danger=%.0f score=%.0f pack=%d attacking=%d",
                                          best.blind ? "blind" : "chose",
                                          defName(best.def).c_str(), rtx, rtz,
                                          best.danger, best.score,
                                          int(raidIds.size()), int(attacking));
                            log(rcbuf);
                        }
                    } else {
                        const EnemyStructureMemory* mem =
                            bestRememberedEnemyStructure(rcx, rcz);
                        if (mem) {
                            rtx = mem->x; rtz = mem->z;
                            rty = cb->Map_getElevationAt
                                      ? cb->Map_getElevationAt(aiId, rtx, rtz) : 50.0f;
                            raidGoalX = rtx; raidGoalY = rty; raidGoalZ = rtz;
                            raidGoalId = mem->id; raidGoalDef = mem->defId;
                            raidGoalValid = true; raidGoalFrame = frame;
                            if (frame - lastRaidMemoryLogFrame >= 600) {
                                lastRaidMemoryLogFrame = frame;
                                char rmbuf[190];
                                std::snprintf(rmbuf, sizeof(rmbuf),
                                              "raid target: remembered %s at (%.0f,%.0f)",
                                              defName(mem->defId).c_str(), rtx, rtz);
                                log(rmbuf);
                            }
                        } else {
                            rtx = enemyBase[0]; rtz = enemyBase[2];
                            rty = enemyBase[1];
                            raidGoalX = rtx; raidGoalY = rty; raidGoalZ = rtz;
                            raidGoalId = -1; raidGoalDef = -1;
                            raidGoalValid = true; raidGoalFrame = frame;
                            if (frame - lastRaidMemoryLogFrame >= 600) {
                                lastRaidMemoryLogFrame = frame;
                                char rmbuf[180];
                                std::snprintf(rmbuf, sizeof(rmbuf),
                                              "raid target: blind enemy base at (%.0f,%.0f)",
                                              rtx, rtz);
                                log(rmbuf);
                            }
                        }
                    }
                }
                raiding = true;
            }
        } else {
            raidGoalValid = false;
        }
        raidCount = int(raidIds.size());
        if (raiding && !wasRaiding) raidLaunchCount++;
        wasRaiding = raiding;

        // Wave reinforcement staging: units produced while an attack is in
        // progress first gather at the rally point, then a whole batch (air
        // bombers/gunships or land units) pushes together instead of running
        // to the front one by one. Air-heavy staging waits for at least 4.
        int stagedCount = 0, stagedAir = 0;
        if (attacking && !defend) {
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                if (homeGuardIds.count(u.id) || (localDefIds.count(u.id) || allyDefIds.count(u.id)) ||
                    builderEscorts.count(u.id))
                    continue;
                if (std::find(scoutIds.begin(), scoutIds.end(), u.id) != scoutIds.end()) continue;
                if (std::find(raidIds.begin(), raidIds.end(), u.id) != raidIds.end()) continue;
                if (waveCommitted.count(u.id)) continue;
                if (airAbortUntilFrame > frame) {
                    auto ud = defs.find(u.def);
                    if (ud != defs.end() && ud->second.isAir) continue;
                }
                if (dist2D(u.x, u.z, stageX, stageZ) < 480.0f) {
                    stagedCount++;
                    auto dit = defs.find(u.def);
                    if (dit != defs.end() && (dit->second.isAir || u.role == UnitRole::Bomber))
                        stagedAir++;
                }
            }
        }
        int waveNeed = std::clamp(attackSize / 2, 2, 6);
        if (stagedAir > 0) {
            int airNeed = std::clamp(nFactory, 3, 6);
            waveNeed = std::max(waveNeed, airNeed);
        }
        if (stagedCount == 0) stagingSinceFrame = -1;
        else if (stagingSinceFrame < 0) stagingSinceFrame = frame;
        if (attacking && !defend && stagedCount > 0) {
            bool trigger = (stagedCount >= waveNeed) ||
                           (stagingSinceFrame >= 0 && frame - stagingSinceFrame > 450);
            if (trigger) {
                // Close the join window: only units already at the rally join
                // this committed wave; later arrivals wait for the next one.
                for (const UnitInfo& u : ownUnits) {
                    if (!u.isCombat || u.beingBuilt) continue;
                    if (homeGuardIds.count(u.id) || (localDefIds.count(u.id) || allyDefIds.count(u.id)) ||
                        builderEscorts.count(u.id))
                        continue;
                    if (std::find(scoutIds.begin(), scoutIds.end(), u.id) != scoutIds.end()) continue;
                    if (std::find(raidIds.begin(), raidIds.end(), u.id) != raidIds.end()) continue;
                    if (airAbortUntilFrame > frame) {
                        auto ud = defs.find(u.def);
                        if (ud != defs.end() && ud->second.isAir) continue;
                    }
                    if (dist2D(u.x, u.z, stageX, stageZ) < 480.0f)
                        waveCommitted.insert(u.id);
                }
                stagingSinceFrame = frame;
            }
        }

        float tx = stageX, ty = stageY, tz = stageZ;
        float airTx = 0.0f, airTy = 0.0f, airTz = 0.0f;
        bool useAirTarget = false;
        bool airHold = false;
        int ownAir = 0;
        float airRiskAA = 0.0f, airBudget = 1.4f;
        float airTargetWorth = 0.0f, airExpectedLoss = 0.0f;
        bool atTarget = false;
        int focusTargetId = -1;
        bool focusIsAir = false;
        int airFocusTargetId = -1;
        float focusTargetHp = 0.0f;
        float focusDoseDps = 0.0f;
        float focusAssignedDps = 0.0f;
        int focusAssignedCount = 0;
        int focusFallbackTargetId = -1;
        float focusFallbackTx = 0.0f, focusFallbackTy = 0.0f, focusFallbackTz = 0.0f;
        float focusFallbackDist = 1e30f;
        if (defend && threat) {
            tx = threat->x; ty = threat->y; tz = threat->z;
            atTarget = true;
        } else if (attacking) {
            // Focus the whole squad on the visible enemy nearest the army
            // centroid; with no enemy in sight, search the next map waypoint.
            const EnemyInfo* focus = nullptr;
            float bestScore = 1e30f;
            int ownAA = 0, ownAirFighters = 0;
            for (const UnitInfo& u : ownUnits) {
                if (!u.isCombat || u.beingBuilt) continue;
                if (u.role == UnitRole::AntiAir) ownAA++;
                auto dit = defs.find(u.def);
                if (dit != defs.end() && dit->second.isAir) {
                    ownAir++;
                    if (dit->second.role == UnitRole::AntiAir ||
                        dit->second.aaDps > 0.01f)
                        ownAirFighters++;
                }
            }
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly) continue;
                // Focus the most killable/high-value LOS target near the
                // squad; AA-capable squads switch to enemy aircraft first.
                float frac = (e.maxHealth > 0.0f) ? std::clamp(e.health / e.maxHealth, 0.15f, 1.0f) : 1.0f;
                float score = dist2D(e.x, e.z, ax, az) * (0.55f + 0.45f * frac);
                if (e.isAir && ownAA > 0) score -= 700.0f;
                score -= std::min(300.0f, e.power * 0.25f);
                bool armed = false;
                float danger = 0.0f;
                auto dit = defs.find(e.def);
                if (dit != defs.end()) {
                    const DefInfo& d = dit->second;
                    armed = d.canAttack &&
                            (d.weaponRange > 1.0f || d.dps > 0.01f ||
                             d.aaDps > 0.01f) && !e.isEconomy;
                    if (armed) {
                        danger = Military::combatPower(d, false, d.speed <= 1.0f);
                        score -= 380.0f + std::min(360.0f, danger * 3.5f);
                        if (d.role == UnitRole::Artillery ||
                            d.role == UnitRole::Heavy ||
                            d.role == UnitRole::AntiAir)
                            score -= 160.0f;
                    }
                    // Unarmed but strategically decisive structures are still
                    // worth focusing: shields open up the enemy cluster, and
                    // nukes/anti-nukes change the strategic exchange.
                    if (!e.isEconomy) {
                        if (d.shieldRadius > 1.0f) score -= 800.0f;
                        if (e.isNuke || e.isAntiNuke) score -= 800.0f;
                    }
                }
                if (!armed) score += 260.0f;
                score -= 180.0f * (1.0f - frac);
                if (frac < 0.35f) score -= 180.0f;
                if (score < bestScore) { bestScore = score; focus = &e; }
            }
            if (focus) {
                tx = focus->x; ty = focus->y; tz = focus->z;
                if (!defend) {
                    focusTargetId = focus->id; focusIsAir = focus->isAir;
                    focusTargetHp = std::max(1.0f, focus->health);
                    // Lethal dose: enough squad dps to kill in ~2.5 seconds,
                    // not the whole squad overkilling one target.
                    focusDoseDps = focusTargetHp / 2.5f;
                    for (const EnemyInfo& e : enemies) {
                        if (e.id == focus->id || e.radarOnly || e.isAir != focus->isAir)
                            continue;
                        float fd = dist2D(e.x, e.z, focus->x, focus->z);
                        if (fd < focusFallbackDist) {
                            focusFallbackDist = fd;
                            focusFallbackTargetId = e.id;
                            focusFallbackTx = e.x; focusFallbackTy = e.y;
                            focusFallbackTz = e.z;
                        }
                    }
                }
            } else if (scouting) {
                tx = sx; ty = sy; tz = sz;
            } else {
                tx = enemyBase[0]; ty = enemyBase[1]; tz = enemyBase[2];
            }
            // Air groups strike enemy economy and strategic value, not cheap
            // chasing targets: visible or remembered static economy, nukes,
            // anti-nukes, shields and valuable long-range guns are scored
            // against nearby AA and the route; mobile support and cheap raiders
            // are skipped. With no known target, a blind enemy-half metal spot
            // is the fallback objective; with nothing worth striking, planes
            // hold at home instead of following the ground army.
            if (ownAir >= 2) {
                struct AirCandidate {
                    float x = 0.0f, y = 0.0f, z = 0.0f;
                    int id = -1;
                    int def = -1;
                    float score = -1e30f;
                    float riskAA = 0.0f;
                    float worth = 0.0f;
                    bool blind = false;
                    bool fromMemory = false;
                    bool valid = false;
                } airBestCand;
                std::vector<int> aaNearIds;
                auto airAAThreatAt = [&](float tx0, float tz0) -> float {
                    float aa = 0.0f;
                    enemyGrid.query(tx0, tz0, 900.0f, aaNearIds);
                    for (int oi : aaNearIds) {
                        if (oi < 0 || oi >= int(enemies.size())) continue;
                        const EnemyInfo& o = enemies[size_t(oi)];
                        float dist = dist2D(o.x, o.z, tx0, tz0);
                        if (dist >= 900.0f) continue;
                        auto od = defs.find(o.def);
                        if (od == defs.end()) continue;
                        const DefInfo& odInfo = od->second;
                        if (!o.isAir && odInfo.role != UnitRole::AntiAir &&
                            odInfo.aaDps <= 0.01f)
                            continue;
                        float w = 0.7f;
                        if (odInfo.aaDps > 0.01f)
                            w = std::clamp(odInfo.aaDps / 10.0f, 0.5f, 2.5f);
                        else if (odInfo.role == UnitRole::AntiAir)
                            w = 1.0f;
                        if (o.isAir) w *= 0.7f;
                        w *= 0.65f + 0.35f * (1.0f - dist / 900.0f);
                        aa += w;
                    }
                    for (const EnemyStructureMemory& ms : enemyStructureMemory) {
                        if (frame - ms.frame > 2400) continue;
                        float dist = dist2D(ms.x, ms.z, tx0, tz0);
                        if (dist >= 900.0f) continue;
                        auto md = defs.find(ms.defId);
                        if (md == defs.end()) continue;
                        const DefInfo& mdInfo = md->second;
                        if (mdInfo.aaDps <= 0.01f &&
                            mdInfo.role != UnitRole::AntiAir)
                            continue;
                        float w = std::clamp(mdInfo.aaDps / 10.0f, 0.5f, 2.5f);
                        if (mdInfo.role == UnitRole::AntiAir) w = std::max(w, 1.0f);
                        w *= 0.55f + 0.35f * (1.0f - dist / 900.0f);
                        aa += w;
                    }
                    float routeDist = dist2D(tx0, tz0, home[0], home[2]);
                    if (routeDist > 2600.0f) {
                        float mxx = (home[0] + tx0) * 0.5f;
                        float mzz = (home[2] + tz0) * 0.5f;
                        float routeAA = 0.0f;
                        enemyGrid.query(mxx, mzz, 900.0f, aaNearIds);
                        for (int ri : aaNearIds) {
                            if (ri < 0 || ri >= int(enemies.size())) continue;
                            const EnemyInfo& re = enemies[size_t(ri)];
                            if (re.radarOnly) continue;
                            auto rd = defs.find(re.def);
                            if (rd == defs.end()) continue;
                            if (rd->second.aaDps <= 0.01f && !re.isAir &&
                                rd->second.role != UnitRole::AntiAir)
                                continue;
                            if (dist2D(re.x, re.z, mxx, mzz) < 900.0f)
                                routeAA += std::clamp(rd->second.aaDps / 12.0f,
                                                      0.4f, 2.0f);
                        }
                        for (const EnemyStructureMemory& ms : enemyStructureMemory) {
                            if (frame - ms.frame > 2400) continue;
                            auto md = defs.find(ms.defId);
                            if (md == defs.end() || md->second.aaDps <= 0.01f) continue;
                            if (dist2D(ms.x, ms.z, mxx, mzz) < 900.0f)
                                routeAA += std::clamp(md->second.aaDps / 12.0f,
                                                      0.4f, 2.0f);
                        }
                        aa += routeAA * 0.30f;
                    }
                    return aa;
                };
                auto considerAir = [&](float tx0, float ty0, float tz0,
                                       int id, int def, float worth,
                                       float bonus, bool fromMemory,
                                       int age, bool blind) {
                    if (worth <= 0.0f) return;
                    float aa = airAAThreatAt(tx0, tz0);
                    float dist = dist2D(tx0, tz0, home[0], home[2]);
                    float sc = bonus + std::min(1700.0f, worth * 0.65f) -
                               std::min(3800.0f, aa * 650.0f) - dist * 0.10f;
                    if (fromMemory)
                        sc -= 260.0f + std::min(650.0f, float(age) * 0.16f);
                    if (blind) sc -= 380.0f;
                    if (!airBestCand.valid || sc > airBestCand.score) {
                        airBestCand.valid = true;
                        airBestCand.x = tx0; airBestCand.y = ty0;
                        airBestCand.z = tz0;
                        airBestCand.id = id; airBestCand.def = def;
                        airBestCand.score = sc;
                        airBestCand.riskAA = aa;
                        airBestCand.worth = worth;
                        airBestCand.blind = blind;
                        airBestCand.fromMemory = fromMemory;
                    }
                };
                std::unordered_set<int> airVisIds;
                for (const EnemyInfo& e : enemies) airVisIds.insert(e.id);
                for (const EnemyInfo& e : enemies) {
                    if (e.radarOnly) continue;
                    if (e.x <= 0.0f || e.z <= 0.0f) continue;
                    auto ed = defs.find(e.def);
                    if (ed == defs.end()) continue;
                    const DefInfo& d = ed->second;
                    float worth = std::max(20.0f, e.power);
                    float bonus = 0.0f;
                    bool strategic = false;
                    if (e.isNuke) {
                        worth = std::max(worth, 1800.0f); bonus += 1400.0f;
                        strategic = true;
                    }
                    if (e.isAntiNuke) {
                        worth = std::max(worth, 1000.0f); bonus += 550.0f;
                        strategic = true;
                    }
                    if (d.shieldRadius > 1.0f) {
                        worth = std::max(worth, 1300.0f); bonus += 750.0f;
                        strategic = true;
                    }
                    if (isStaticEconomyDef(e.def)) {
                        worth = std::max(worth, staticEconomyValue(e.def, false));
                        bonus += 480.0f;
                    } else if (!strategic) {
                        if (d.speed > 1.0f) {
                            // Mobile targets: never chase support/resurrect bots
                            // or cheap raiders with aircraft; interceptors handle air.
                            if (e.isAir || e.isConstructor || d.canResurrect ||
                                !d.canAttack || worth < 220.0f)
                                continue;
                            if (d.weaponRange >= 600.0f &&
                                d.role == UnitRole::Artillery)
                                bonus += 240.0f;
                            bonus -= 150.0f;
                        } else if (d.canAttack && d.weaponRange >= 600.0f) {
                            worth = std::max(worth, d.costMetal);
                            bonus += 220.0f;
                        } else {
                            continue;
                        }
                    }
                    if (worth < 80.0f && bonus < 300.0f) continue;
                    considerAir(e.x, e.y, e.z, e.id, e.def, worth, bonus,
                                false, 0, false);
                }
                for (const EnemyStructureMemory& ms : enemyStructureMemory) {
                    if (airVisIds.count(ms.id)) continue;
                    int age = frame - ms.frame;
                    if (age < 0 || age > 4200) continue;
                    auto md = defs.find(ms.defId);
                    if (md == defs.end()) continue;
                    float worth = 0.0f;
                    if (isStaticEconomyDef(ms.defId))
                        worth = staticEconomyValue(ms.defId, true) *
                                (1.0f - std::min(0.45f, float(age) / 4200.0f * 0.5f));
                    else if (md->second.speed <= 1.0f &&
                             md->second.weaponRange >= 600.0f &&
                             md->second.canAttack)
                        worth = std::max(80.0f, md->second.costMetal * 0.8f);
                    if (worth <= 0.0f) continue;
                    considerAir(ms.x, 50.0f, ms.z, -1, ms.defId, worth,
                                440.0f, true, age, false);
                }
                if (!airBestCand.valid) {
                    int ns = int(metalSpots.size() / 2);
                    for (int idx = 0; idx < ns; ++idx) {
                        float sx0 = spotX(idx), sz0 = spotZ(idx);
                        if (dist2D(sx0, sz0, enemyBase[0], enemyBase[2]) >=
                            dist2D(sx0, sz0, home[0], home[2]))
                            continue;
                        bool ownHere = false;
                        for (const UnitInfo& u : ownUnits) {
                            if (!u.beingBuilt && u.isExtractor &&
                                dist2D(u.x, u.z, sx0, sz0) < 180.0f) {
                                ownHere = true; break;
                            }
                        }
                        if (ownHere) continue;
                        considerAir(sx0, 50.0f, sz0, -1, mexDef, 140.0f,
                                    0.0f, false, 0, true);
                    }
                }
                if (airBestCand.valid) {
                    float fighterCover = float(ownAirFighters) * 0.45f;
                    float riskAA = std::max(0.0f, airBestCand.riskAA - fighterCover);
                    float budget = std::max(1.4f, 0.55f * float(ownAir));
                    airRiskAA = riskAA;
                    airBudget = budget;
                    airTargetWorth = airBestCand.worth;
                    airExpectedLoss = riskAA * 55.0f;
                    if (riskAA > budget || airAbortUntilFrame > frame ||
                        airExpectedLoss > airTargetWorth * 1.25f) {
                        airHold = true;
                    } else {
                        airTx = airBestCand.x; airTy = airBestCand.y;
                        airTz = airBestCand.z;
                        useAirTarget = true;
                        airFocusTargetId = airBestCand.id;
                        if (frame - lastAirTargetLogFrame >= 600) {
                            lastAirTargetLogFrame = frame;
                            char atbuf[230];
                            std::snprintf(atbuf, sizeof(atbuf),
                                          "air target: %s%s at (%.0f,%.0f) riskAA=%.1f budget=%.1f fighters=%d worth=%.0f loss=%.0f%s",
                                          airBestCand.blind ? "blind " : (airBestCand.fromMemory ? "remembered " : ""),
                                          defName(airBestCand.def).c_str(),
                                          airBestCand.x, airBestCand.z, riskAA, budget,
                                          ownAirFighters, airTargetWorth, airExpectedLoss,
                                          airBestCand.id >= 0 ? "" : " (area)");
                            log(atbuf);
                        }
                    }
                } else {
                    // Only log/hold against contacts we can actually see;
                    // radar-only ghosts are not a precision-strike decision.
                    for (const EnemyInfo& e : enemies) {
                        if (!e.radarOnly) { airHold = true; break; }
                    }
                }
            }
            atTarget = true;
        }
        // Air wing massing: strike aircraft hold at the air plant until a
        // coherent wing is ready (need grows with owned air plants). Small
        // packs do not trickle into AA one plane at a time.
        if (!defend && attacking) {
            int ownStrikeAir = 0, ownAirPlants = 0;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt) continue;
                if (u.def == airFactoryDef || u.def == advAirFactoryDef) {
                    ownAirPlants++; continue;
                }
                if (!u.isCombat) continue;
                auto dit = defs.find(u.def);
                if (dit == defs.end() || !dit->second.isAir) continue;
                if (dit->second.isBuilder) continue;
                if (dit->second.role == UnitRole::AntiAir ||
                    dit->second.role == UnitRole::Scout)
                    continue;
                ownStrikeAir++;
            }
            int airWingNeed = std::clamp(2 + ownAirPlants, 2, 6);
            int enemyAirNow = countEnemyAir();
            int enemyAirMemNow = rememberedEnemyAirCount();
            int ownAirFighters = 0;
            for (const UnitInfo& au : ownUnits) {
                if (au.beingBuilt || !au.isCombat) continue;
                auto ad = defs.find(au.def);
                if (ad != defs.end() && ad->second.isAir &&
                    (ad->second.role == UnitRole::AntiAir || ad->second.aaDps > 0.01f))
                    ownAirFighters++;
            }
            int desiredFightersWing = std::max(1, (enemyAirNow + enemyAirMemNow) / 2 +
                                                   ownStrikeAir / 3 + 1);
            if (ownStrikeAir > 0 && ownStrikeAir < airWingNeed) {
                airHold = true;
            }
            if (ownStrikeAir > 0 || ownAirFighters > 0) {
                if (airHold && useAirTarget) airWingState = 2;
                else if (airHold || ownStrikeAir < airWingNeed) airWingState = 1;
                else if (airAbortUntilFrame > frame) airWingState = 3;
                else if (useAirTarget) airWingState = 2;
                else airWingState = 0;
                if (useAirTarget && !airHold) airWingState = 2;
                if (airAbortUntilFrame > frame) airWingState = 3;
                if (frame - lastAirWingLogFrame >= 600) {
                    lastAirWingLogFrame = frame;
                    char awbuf[230];
                    std::snprintf(awbuf, sizeof(awbuf),
                                  "air wing: strike=%d need=%d plants=%d hold=%d fighters=%d fightersNeed=%d state=%d",
                                  ownStrikeAir, airWingNeed, ownAirPlants,
                                  int(airHold), ownAirFighters, desiredFightersWing,
                                  airWingState);
                    log(awbuf);
                }
            }
        }
        if (airAbortUntilFrame > frame && ownAir > 0) airHold = true;
        if (airHold && ownAir > 0 &&
            frame - lastAirHoldLogFrame >= 600) {
            lastAirHoldLogFrame = frame;
            char ahbuf[220];
            std::snprintf(ahbuf, sizeof(ahbuf),
                          "air strike held: ownAir=%d riskAA=%.1f budget=%.1f abort=%d",
                          ownAir, airRiskAA, airBudget,
                          int(airAbortUntilFrame > frame));
            log(ahbuf);
        }

        // Fighter intercept: AA-capable air units break off to engage visible
        // enemy aircraft threatening own airspace even while bombers are held.
        int airInterceptId = -1;
        float airInterceptScore = 1e30f;
        {
            float airCX = home[0], airCZ = home[2];
            int nOwnAirPos = 0;
            float sxAir = 0.0f, szAir = 0.0f;
            for (const UnitInfo& u : ownUnits) {
                auto dit = defs.find(u.def);
                if (u.beingBuilt || dit == defs.end() || !dit->second.isAir) continue;
                sxAir += u.x; szAir += u.z; nOwnAirPos++;
            }
            if (nOwnAirPos > 0) { airCX = sxAir / nOwnAirPos; airCZ = szAir / nOwnAirPos; }
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly || !e.isAir) continue;
                float dHome = dist2D(e.x, e.z, home[0], home[2]);
                float dAir = dist2D(e.x, e.z, airCX, airCZ);
                if (dHome > 4200.0f && dAir > 2600.0f) continue;
                float sc = std::min(dHome, dAir + 500.0f);
                if (auto ed = defs.find(e.def); ed != defs.end()) {
                    // Prioritize enemy bombers/heavy aircraft and nukes over
                    // scouts/fighters when choosing an intercept target.
                    if (e.isNuke || ed->second.role == UnitRole::Bomber) sc -= 1400.0f;
                    else if (ed->second.role == UnitRole::Heavy ||
                             ed->second.role == UnitRole::Assault) sc -= 500.0f;
                    else if (ed->second.role == UnitRole::Scout) sc += 300.0f;
                }
                if (sc < airInterceptScore) {
                    airInterceptScore = sc;
                    airInterceptId = e.id;
                }
            }
        }

        // Naval group: water-only combat units get their own water target
        // (visible enemy ships or water-borne targets) or patrol the local
        // water point, instead of being ordered to drive onto land with the
        // ground army.
        int ownNaval = 0;
        for (const UnitInfo& u : ownUnits) {
            if (u.beingBuilt || !u.isCombat) continue;
            if (isWaterOnlyDef(u.def)) ownNaval++;
        }
        const EnemyInfo* navalTarget = nullptr;
        float navalRallyX = waterPoint[0], navalRallyZ = waterPoint[1];
        if (ownNaval > 0) {
            if (!hasWaterNear) {
                float sx = 0, sz = 0; int n = 0;
                for (const UnitInfo& u : ownUnits) {
                    if (u.beingBuilt || !u.isCombat || !isWaterOnlyDef(u.def)) continue;
                    sx += u.x; sz += u.z; n++;
                }
                if (n > 0) { navalRallyX = sx / n; navalRallyZ = sz / n; }
            } else {
                float dx = waterPoint[0] - home[0], dz = waterPoint[1] - home[2];
                float len = std::sqrt(dx * dx + dz * dz);
                if (len > 1.0f) {
                    navalRallyX = clampMapX(waterPoint[0] + dx / len * 140.0f, 240.0f);
                    navalRallyZ = clampMapZ(waterPoint[1] + dz / len * 140.0f, 240.0f);
                }
            }
            float bestNavalD = 1e30f;
            for (const EnemyInfo& e : enemies) {
                if (e.radarOnly || e.isAir) continue;
                bool waterEnemy = isWaterOnlyDef(e.def) || enemyIsOnWater(e);
                if (!waterEnemy) continue;
                float d = dist2D(e.x, e.z, navalRallyX, navalRallyZ);
                if (d > 6500.0f) continue;
                if (d < bestNavalD) { bestNavalD = d; navalTarget = &e; }
            }
            if (frame - lastNavalLogFrame >= 900) {
                lastNavalLogFrame = frame;
                char nvbuf[190];
                std::snprintf(nvbuf, sizeof(nvbuf),
                              "naval group: ships=%d target=%s at (%.0f,%.0f) water=(%.0f,%.0f)",
                              ownNaval, navalTarget ? "enemy" : "patrol",
                              navalTarget ? navalTarget->x : navalRallyX,
                              navalTarget ? navalTarget->z : navalRallyZ,
                              waterPoint[0], waterPoint[1]);
                log(nvbuf);
            }
        }

        // Explicit squad ownership for this tick: each mobile combat unit gets
        // one role; assignment precedence matches the dispatch order below so
        // overlapping candidates never receive two conflicting roles.
        armyRoleByUnit.clear();
        int roleCounts[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt) continue;
            int role = 7; // holding/forming
            if (defend) role = 1; // all combat units answer a base attack together
            else if (builderEscorts.count(u.id)) role = 6;
            else if ((localDefIds.count(u.id) || allyDefIds.count(u.id))) role = 2;
            else if (homeGuardIds.count(u.id)) role = 3;
            else if (std::find(scoutIds.begin(), scoutIds.end(), u.id) != scoutIds.end())
                role = 4;
            else if (std::find(raidIds.begin(), raidIds.end(), u.id) != raidIds.end())
                role = 5;
            else if (attacking) role = 1;
            armyRoleByUnit[u.id] = role;
            roleCounts[role]++;
        }
        if (frame - lastArmyRoleLogFrame >= 900) {
            int totalRoles = 0;
            for (int r = 1; r <= 7; ++r) totalRoles += roleCounts[r];
            if (totalRoles > 0) {
                lastArmyRoleLogFrame = frame;
                char rbuf[230];
                std::snprintf(rbuf, sizeof(rbuf),
                              "army roles: main=%d local=%d guard=%d scout=%d raid=%d escort=%d hold=%d squads=%d",
                              roleCounts[1], roleCounts[2], roleCounts[3],
                              roleCounts[4], roleCounts[5], roleCounts[6],
                              roleCounts[7], squadCountActive);
                log(rbuf);
            }
        }

        for (const UnitInfo& u : ownUnits) {
            if (!u.isCombat || u.beingBuilt) continue;
            bool unitAirNow = false;
            bool unitCanHitAir = false;
            bool unitNaval = false;
            if (auto dit = defs.find(u.def); dit != defs.end()) {
                unitAirNow = dit->second.isAir;
                unitCanHitAir = (u.role == UnitRole::AntiAir ||
                                 dit->second.aaDps > 0.01f);
                unitNaval = isWaterOnlyDef(u.def);
            }

            if (retreatOrderFrame == frame && !defend && !unitNaval) {
                float rgx = stageX, rgz = stageZ;
                rallyPointForUnit(u, rgx, rgz, stageX, stageZ);
                float rgy = cb->Map_getElevationAt
                                ? cb->Map_getElevationAt(aiId, rgx, rgz) : rally[1];
                if (dist2D(u.x, u.z, rgx, rgz) > 120.0f)
                    issueFight(u.id, rgx, rgy, rgz);
                continue;
            }
            // Micro-level survival: heavily damaged units pull back to the
            // base edge (or the naval rally point / nearest air plant) and
            // wait for repair.
            if (u.maxHealth > 0.0f) {
                float threshold = (u.role == UnitRole::Heavy) ? 0.28f : 0.35f;
                if (u.health < u.maxHealth * threshold) {
                    float rX = unitNaval ? navalRallyX : home[0];
                    float rZ = unitNaval ? navalRallyZ : home[2];
                    if (unitAirNow) {
                        float ax = rX, ay = home[1], az = rZ;
                        bool haveAirPlant = nearestAirPlantPos(u.x, u.z, ax, ay, az);
                        if (haveAirPlant) { rX = ax; rZ = az; }
                        if (frame - lastAirRetreatLogFrame >= 300) {
                            lastAirRetreatLogFrame = frame;
                            char arbuf[190];
                            std::snprintf(arbuf, sizeof(arbuf),
                                          "air retreat: %s#%d hp=%.0f%% -> %s(%.0f,%.0f)",
                                          defName(u.def).c_str(), u.id,
                                          100.0f * u.health / std::max(1.0f, u.maxHealth),
                                          haveAirPlant ? "air plant" : "home", rX, rZ);
                            log(arbuf);
                        }
                    }
                    if (dist2D(u.x, u.z, rX, rZ) > 300.0f && u.commands == 0) {
                        float rY = cb->Map_getElevationAt
                                       ? cb->Map_getElevationAt(aiId, rX, rZ)
                                       : home[1];
                        issueFight(u.id, rX, rY, rZ);
                    }
                    continue;
                }
            }
            if (unitNaval) {
                float ntx = navalTarget ? navalTarget->x : navalRallyX;
                float ntz = navalTarget ? navalTarget->z : navalRallyZ;
                float nty = cb->Map_getElevationAt
                                ? cb->Map_getElevationAt(aiId, ntx, ntz) : 0.0f;
                if (dist2D(u.x, u.z, ntx, ntz) > 120.0f || (navalTarget && u.commands == 0))
                    issueFight(u.id, ntx, nty, ntz);
                continue;
            }
            if (unitAirNow && unitCanHitAir && airInterceptId >= 0 &&
                !builderEscorts.count(u.id)) {
                if (issueAttackUnit(u.id, airInterceptId)) {
                    if (frame - lastAirInterceptLogFrame >= 300) {
                        lastAirInterceptLogFrame = frame;
                        char aibuf[190];
                        std::snprintf(aibuf, sizeof(aibuf),
                                      "air intercept: %s#%d -> enemy air#%d",
                                      defName(u.def).c_str(), u.id, airInterceptId);
                        log(aibuf);
                    }
                    continue;
                }
            }
            if (defend && threat) {
                // Full base defence: every combat unit (including escorts,
                // scouts, raiders, home guard and aircraft) is ordered onto
                // the threat, overriding stale guard/move/attack orders. Each
                // fighting group takes its own flank slot so the defence is a
                // ring of squads, not one stacked blob.
                float fx = 0.0f, fz = 0.0f;
                formationPointForUnit(u, threat->x, threat->z, 62.0f, fx, fz, 165.0f);
                float fy = cb->Map_getElevationAt
                               ? cb->Map_getElevationAt(aiId, fx, fz) : threat->y;
                if (u.commands == 0 ||
                    dist2D(u.x, u.z, fx, fz) > 150.0f ||
                    currentGuardTarget(u.id) >= 0) {
                    issueFight(u.id, fx, fy, fz);
                }
                continue;
            }
            if (unitAirNow && airHold) {
                float ax = home[0], ay = home[1], az = home[2];
                nearestAirPlantPos(u.x, u.z, ax, ay, az);
                if (dist2D(u.x, u.z, ax, az) > 350.0f)
                    issueMove(u.id, ax, ay, az);
                continue;
            }
            if (builderEscorts.count(u.id)) continue;
            if (!defend && !localDefend) {
                auto sq = squadByUnit.find(u.id);
                if (sq != squadByUnit.end() && squadFallingBack.count(sq->second)) {
                    float rgx = stageX, rgz = stageZ;
                    rallyPointForUnit(u, rgx, rgz, stageX, stageZ);
                    if (u.commands == 0 && dist2D(u.x, u.z, stageX, stageZ) > 180.0f) {
                        float rgy = cb->Map_getElevationAt
                                        ? cb->Map_getElevationAt(aiId, rgx, rgz) : rally[1];
                        issueFight(u.id, rgx, rgy, rgz);
                    }
                    continue;
                }
            }
            if (allyThreat && allyDefIds.count(u.id)) {
                if (issueFight(u.id, allyThreat->x, allyThreat->y, allyThreat->z))
                    continue;
            }
            if (localDefend && threat && (localDefIds.count(u.id) || allyDefIds.count(u.id))) {
                float lx = threat->x, ly = threat->y, lz = threat->z;
                int curGuard = currentGuardTarget(u.id);
                if (curGuard >= 0 || dist2D(u.x, u.z, lx, lz) > 120.0f)
                    issueFight(u.id, lx, ly, lz);
                continue;
            }
            if (homeGuardIds.count(u.id) && !defend) {
                if (u.commands == 0 && guardTargetId >= 0)
                    issueGuard(u.id, guardTargetId);
                continue;
            }

            // Unstick stationary combat units that still hold a stale move/
            // fight order on a cliff/water chokepoint. Skip units near enemies
            // so active fights are not disturbed.
            auto sit = stuckUnits.find(u.id);
            if (sit == stuckUnits.end()) {
                stuckUnits[u.id] = StuckUnitInfo{u.x, u.z, 0};
            } else {
                StuckUnitInfo& si = sit->second;
                if (u.commands <= 0 || dist2D(u.x, u.z, si.x, si.z) > 28.0f) {
                    si.x = u.x; si.z = u.z; si.stationaryTicks = 0;
                } else if (!unitAirNow && u.role != UnitRole::Support) {
                    bool nearEnemy = false;
                    for (const EnemyInfo& e : enemies) {
                        if (dist2D(e.x, e.z, u.x, u.z) < 900.0f) { nearEnemy = true; break; }
                    }
                    if (!nearEnemy) {
                        si.stationaryTicks++;
                        if (si.stationaryTicks >= 12) {
                            float prefX = tx, prefZ = tz;
                            if (dist2D(u.x, u.z, prefX, prefZ) < 100.0f) {
                                prefX = stageX; prefZ = stageZ;
                            }
                            float rx = 0.0f, rz = 0.0f;
                            if (findRecoveryWaypoint(u.x, u.z, prefX, prefZ, u.id, rx, rz)) {
                                float ry = cb->Map_getElevationAt
                                               ? cb->Map_getElevationAt(aiId, rx, rz) : u.y;
                                issueFight(u.id, rx, ry, rz);
                                if (frame - lastStuckLogFrame >= 300) {
                                    lastStuckLogFrame = frame;
                                    char sbuf[192];
                                    std::snprintf(sbuf, sizeof(sbuf),
                                                  "stuck recovery unit=%s#%d(%d) at (%.0f,%.0f) -> (%.0f,%.0f)",
                                                  defName(u.def).c_str(), u.id, u.def, u.x, u.z, rx, rz);
                                    log(sbuf);
                                }
                            }
                            si.x = u.x; si.z = u.z; si.stationaryTicks = 0;
                            continue;
                        }
                    } else {
                        si.x = u.x; si.z = u.z; si.stationaryTicks = 0;
                    }
                } else {
                    si.x = u.x; si.z = u.z; si.stationaryTicks = 0;
                }
            }

            if (raiding && std::find(raidIds.begin(), raidIds.end(), u.id) != raidIds.end()) {
                if (u.commands == 0 && dist2D(u.x, u.z, rtx, rtz) > 160.0f) {
                    issueFight(u.id, rtx, rty, rtz);
                }
                continue;
            }
            if ((scouting || reconScout) &&
                std::find(scoutIds.begin(), scoutIds.end(), u.id) != scoutIds.end()) {
                if (u.commands == 0 && dist2D(u.x, u.z, sx, sz) > 140.0f) {
                    issueFight(u.id, sx, sy, sz);
                }
                continue;
            }
            if (attacking && !defend && focusTargetId < 0) {
                bool nearRally = dist2D(u.x, u.z, stageX, stageZ) < 480.0f;
                bool stagingZone = nearRally || dist2D(u.x, u.z, home[0], home[2]) < 1400.0f;
                if (stagingZone) {
                    if (!nearRally) {
                        // Uncommitted new reinforcement walks to the forward
                        // staging point; committed units proceed.
                        if (waveCommitted.count(u.id)) {
                            // continue to normal attack ordering below
                        } else {
                            float rgx = stageX, rgz = stageZ;
                            formationPointForUnit(u, stageX, stageZ, 115.0f, rgx, rgz, 230.0f);
                            if (u.commands == 0 && dist2D(u.x, u.z, stageX, stageZ) > 160.0f) {
                                float rgy = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, rgx, rgz) : stageY;
                                issueFight(u.id, rgx, rgy, rgz);
                            }
                            continue;
                        }
                    } else if (!waveCommitted.count(u.id)) {
                        // At staging point but outside the committed wave: hold.
                        continue;
                    }
                }
            }
            if (u.commands > 0) continue;

            bool unitAir = false;
            if (auto dit = defs.find(u.def); dit != defs.end()) unitAir = dit->second.isAir;
            float uTx = tx, uTy = ty, uTz = tz;
            if (attacking && !defend && unitAir && useAirTarget) {
                uTx = airTx; uTy = airTy; uTz = airTz;
            }
            if (!atTarget) {
                // Gather at the forward staging point; do not re-order units there.
                if (dist2D(u.x, u.z, stageX, stageZ) < 260.0f) continue;
                float rgx = stageX, rgz = stageZ;
                formationPointForUnit(u, stageX, stageZ, 115.0f, rgx, rgz, 230.0f);
                uTx = rgx; uTz = rgz;
                uTy = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, rgx, rgz) : ty;
            }
            // Focus fire: air strikes use the independently chosen air target
            // (valuable economy/strategic target with acceptable AA risk),
            // while ground squads use the nearest ground focus.
            if (unitAirNow && useAirTarget && attacking && !defend) {
                if (airFocusTargetId >= 0) {
                    if (issueAttackUnit(u.id, airFocusTargetId)) continue;
                } else if (issueFight(u.id, airTx, airTy, airTz)) {
                    continue;
                }
            } else if (attacking && !defend && focusTargetId >= 0 &&
                       (!focusIsAir || unitCanHitAir)) {
                if (!unitAirNow && isFlankSquadUnit(u.id)) {
                    float anchorX = tx, anchorZ = tz;
                    squadAnchorForUnit(u.id, tx, tz, 230.0f, anchorX, anchorZ);
                    if (dist2D(u.x, u.z, anchorX, anchorZ) > 280.0f) {
                        if (u.commands == 0) {
                            float sx = 0.0f, sz = 0.0f;
                            formationPointForUnit(u, tx, tz, 78.0f, sx, sz, 230.0f);
                            float sy = cb->Map_getElevationAt
                                           ? cb->Map_getElevationAt(aiId, sx, sz) : ty;
                            issueFight(u.id, sx, sy, sz);
                        }
                        continue;
                    }
                }
                float udps = 0.0f;
                if (auto udit = defs.find(u.def); udit != defs.end())
                    udps = std::max(0.0f, udit->second.dps + udit->second.aaDps);
                bool takeDose = focusAssignedCount == 0 ||
                                focusAssignedDps < focusDoseDps ||
                                focusTargetHp < 1.0f;
                if (takeDose) {
                    if (issueAttackUnit(u.id, focusTargetId)) {
                        focusAssignedCount++;
                        focusAssignedDps += udps;
                        continue;
                    }
                }
                // Enough damage is already assigned to kill the focus target;
                // send surplus shooters at the next target instead of piling on.
                focusDoseSkips++;
                if (focusFallbackTargetId >= 0 &&
                    issueAttackUnit(u.id, focusFallbackTargetId)) continue;
                uTx = focusFallbackTargetId >= 0 ? focusFallbackTx : uTx;
                uTy = focusFallbackTargetId >= 0 ? focusFallbackTy : uTy;
                uTz = focusFallbackTargetId >= 0 ? focusFallbackTz : uTz;
            }
            float mx = uTx, my = uTy, mz = uTz;
            if (atTarget && (attacking || defend)) {
                float fx = uTx, fz = uTz;
                formationPointForUnit(u, uTx, uTz, 95.0f, fx, fz, 230.0f);
                // Range-aware stand-off: long-range squads stop on a ring
                // behind the formation instead of closing to the same point
                // as melee/assault units. Uses the unit's actual discovered
                // weapon range and stays on the unit's approach side.
                auto rdit = defs.find(u.def);
                if (rdit != defs.end() &&
                    (rdit->second.role == UnitRole::Artillery ||
                     rdit->second.role == UnitRole::Skirmish) &&
                    rdit->second.weaponRange > 120.0f) {
                    float standoff = std::clamp(rdit->second.weaponRange * 0.72f,
                                                180.0f, 620.0f);
                    float dx = u.x - uTx, dz = u.z - uTz;
                    float len = std::sqrt(dx * dx + dz * dz);
                    if (len > 1.0f) {
                        float dirX = dx / len, dirZ = dz / len;
                        float lateral = float((static_cast<long long>(u.id) * 97) % 21 - 10) * 11.0f;
                        float px = uTx + dirX * standoff - dirZ * lateral;
                        float pz = uTz + dirZ * standoff + dirX * lateral;
                        px = clampMapX(px, 120.0f);
                        pz = clampMapZ(pz, 120.0f);
                        if (isUnitOpenGround(px, pz, 45.0f, 35.0f)) {
                            float prevLen = std::sqrt((fx - uTx) * (fx - uTx) +
                                                      (fz - uTz) * (fz - uTz));
                            float newLen = std::sqrt((px - uTx) * (px - uTx) +
                                                     (pz - uTz) * (pz - uTz));
                            if (newLen > prevLen) { fx = px; fz = pz; }
                        }
                    }
                }
                mx = fx; mz = fz;
                my = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, mx, mz) : uTy;
            }
            if (!unitAir && pathCrossesWater(u.x, u.z, mx, mz)) {
                float wx = 0.0f, wz = 0.0f;
                if (findLandCorridorWaypoint(u.x, u.z, mx, mz, wx, wz)) {
                    mx = wx; mz = wz;
                    my = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, mx, mz) : uTy;
                }
            }
            if (attacking && !defend && !unitAir) {
                float dxp = 0.0f, dzp = 0.0f;
                if (threatDetour(u.x, u.z, mx, mz, dxp, dzp)) {
                    mx = dxp; mz = dzp;
                    my = cb->Map_getElevationAt ? cb->Map_getElevationAt(aiId, mx, mz) : uTy;
                }
            }
            issueFight(u.id, mx, my, mz);
        }
    }

    void noteTickMs(double ms) {
        if (ms < 0.0 || ms > 60000.0) return;
        perfSumMs += ms;
        if (ms > perfMaxMs) perfMaxMs = ms;
        perfSamples++;
        totalTickMs += ms;
        if (ms > totalTickMaxMs) totalTickMaxMs = ms;
        totalTickSamples++;
    }

    void shutdownLog() const {
        char buf[320];
        std::snprintf(buf, sizeof(buf),
                      "summary team=%d frame=%d buildOrders=%d fightOrders=%d units=%zu enemies=%zu home=(%.0f,%.0f) diff=%d aggr=%d",
                      team, frame, statsBuildOrders, statsFightOrders, ownUnits.size(), enemies.size(),
                      home[0], home[2], difficulty, aggression);
        log(buf);
        float avgTick = totalTickSamples > 0
                            ? float(totalTickMs / double(totalTickSamples)) : 0.0f;
        char mbuf[640];
        std::snprintf(mbuf, sizeof(mbuf),
                      "metrics team=%d ticks=%d avgTickMs=%.2f maxTickMs=%.2f structureOrders=%d factoryOrders=%d reclaimOrders=%d repairOrders=%d guardOrders=%d moveOrders=%d stopOrders=%d stockpileOrders=%d launchOrders=%d fightOrders=%d losses=%d peakUnits=%d peakCombat=%d peakBuilders=%d peakEnemies=%d peakEnemyAir=%d totalBuildOrders=%d",
                      team, statsTicks, avgTick, float(totalTickMaxMs),
                      statsStructureOrders, statsFactoryOrders, statsReclaimOrders,
                      statsRepairOrders, statsGuardOrders, statsMoveOrders,
                      statsStopOrders, statsStockpileOrders, statsLaunchOrders,
                      statsFightOrders, statsStructureLosses, statsPeakUnits,
                      statsPeakCombat, statsPeakBuilders, statsPeakEnemies,
                      statsPeakEnemyAir, statsBuildOrders);
        log(mbuf);
    }

    void tick(int newFrame) {
        frame = newFrame;
        if (!ready) return;
        if (!discovered) {
            discoverDefs();
            if (!discovered) return;
            discoverMetalSpots();
        }
        if (!discovered) return;
        if (!metalSpotsScanned && frame % TICK_FRAMES == 0) discoverMetalSpots();
        if (discovered && navalFactoryDef >= 0 && !hasWaterNear && waterScanAttempts < 3 &&
            frame > 0 && frame % 1800 == 0) {
            detectWaterNear();
        }
        if (!greeted) {
            greeted = true;
            sendChat(std::string("KorgAI v") + KORGAI_VERSION + " online");
        }
        if (frame % TICK_FRAMES != 0) return;
        tickStartTime = std::chrono::steady_clock::now();
        tickTimerActive = true;
        const auto collectStart = tickStartTime;

        collectUnits();
        if (frame == 0 && !rosterLogged0) { rosterLogged0 = true; logRoster("roster@0"); }
        if (frame == 360 && !rosterLogged360) { rosterLogged360 = true; logRoster("roster@360"); }
        if (lastVisionMapFrame < 0 || frame % 60 == 0) refreshVisionMaps();
        collectEnemies();
        if (!enemies.empty()) lastEnemySeenFrame = frame;
        updateThreatGrid();
        updateEnemyMobileMemory();
        if (!spotHeat.empty() && frame % 30 == 0) {
            for (float& h : spotHeat) h *= 0.985f;
        }
        updateStructureMemory();
        updateEnemyStructureMemory();
        updateFrontGeometry();
        updateStrategyProfile();
        cleanupPending();
        {
            auto t1 = std::chrono::steady_clock::now();
            perfSlices.collectMs +=
                std::chrono::duration<double, std::milli>(t1 - collectStart).count();
        }

        int nMex = 0, nAdvMex = 0, nEnergy = 0, nAdvEnergy = 0, nFusion = 0, nAdvFusion = 0;
        int nFactory = 0, nFactoryTotal = 0, nAdvFactory = 0, nGant = 0;
        int nAirFactory = 0, nAdvAirFactory = 0, nConverter = 0, nJammer = 0;
        int nConstructors = 0, nCombat = 0, nDefense = 0, nAA = 0, nRadar = 0, nNano = 0, nShield = 0;
        int nAntinuke = 0, nNuke = 0, nLRPC = 0, nNavalFactory = 0, nResurrect = 0;
        for (const UnitInfo& u : ownUnits) {
            // Buildings still under construction count as planned so we do not
            // place duplicates; mobile units only count once finished.
            if (u.isExtractor) nMex++;
            if (u.def == advMexDef) nAdvMex++;
            if (u.def == energyDef || u.def == solarDef || u.def == windDef) nEnergy++;
            if (u.def == advEnergyDef) nAdvEnergy++;
            if (u.def == fusionDef) nFusion++;
            if (u.def == advancedFusionDef) nAdvFusion++;
            if (u.isFactory) nFactoryTotal++;
            if (u.def == factoryDef) nFactory++;
            if (u.def == advFactoryDef) nAdvFactory++;
            if (u.def == gantDef) nGant++;
            if (u.def == airFactoryDef) nAirFactory++;
            if (u.def == advAirFactoryDef) nAdvAirFactory++;
            if (u.def == navalFactoryDef) nNavalFactory++;
            if (u.def == radarDef || u.def == advRadarDef) nRadar++;
            if (u.def == converterDef || u.def == advConverterDef) nConverter++;
            if (u.def == jammerDef) nJammer++;
            if (u.def == aaDef || u.def == heavyAADef || u.def == eliteAADef) nAA++;
            if (u.def == nanoDef || u.def == advNanoDef) nNano++;
            if (u.def == antinukeDef) nAntinuke++;
            if (u.def == nukeDef) nNuke++;
            if (u.def == lrpcDef) nLRPC++;
            if (u.def == shieldDef) nShield++;
            if (u.def == resurrectDef) nResurrect++;
            if (isConstructionUnit(u)) nConstructors++;
            if (!u.beingBuilt && u.isCombat) nCombat++;
            if (isCombatDefense(u) && u.def != aaDef && u.def != heavyAADef &&
                u.def != eliteAADef) nDefense++;
        }
        statsTicks++;
        statsPeakUnits = std::max(statsPeakUnits, int(ownUnits.size()));
        statsPeakCombat = std::max(statsPeakCombat, nCombat);
        statsPeakBuilders = std::max(statsPeakBuilders, nConstructors);
        statsPeakEnemies = std::max(statsPeakEnemies, int(enemies.size()));
        int enemyAirNow = 0;
        for (const EnemyInfo& e : enemies) if (e.isAir) enemyAirNow++;
        statsPeakEnemyAir = std::max(statsPeakEnemyAir, enemyAirNow);

        bool advFactoryComplete = false;
        for (const UnitInfo& u : ownUnits)
            if (u.def == advFactoryDef && !u.beingBuilt) { advFactoryComplete = true; break; }
        if (!t2CompleteLogged && advFactoryComplete) {
            t2CompleteLogged = true;
            char tbuf[128];
            std::snprintf(tbuf, sizeof(tbuf), "t2 plan: lab complete at %.1fs (frame=%d)",
                          float(frame) / 30.0f, frame);
            log(tbuf);
        }
        float mIncome = cb->Economy_getIncome ? cb->Economy_getIncome(aiId, metalId) : 0.0f;
        runBuilderSafety();

        auto sliceStart = std::chrono::steady_clock::now();
        assignBuilderTasks(nMex, nEnergy, nAdvEnergy, nFusion, nFactory, nAdvFactory, nGant,
                           nAirFactory, nAdvAirFactory,
                           nDefense, nAA, nRadar, nNano, nConverter, nJammer,
                           nAntinuke, nNuke, nLRPC, nNavalFactory,
                           pendingCount(0), pendingCount(1), pendingCount(2),
                           pendingCount(5), pendingCount(8), pendingCount(3), pendingCount(7),
                           pendingCount(4), pendingCount(6), pendingCount(9),
                           pendingCount(10), pendingCount(11), pendingCount(13),
                           pendingCount(14), pendingCount(15),
                           pendingCount(17), pendingCount(18), pendingCount(19), pendingCount(16));
        {
            auto t1 = std::chrono::steady_clock::now();
            perfSlices.assignMs += std::chrono::duration<double, std::milli>(t1 - sliceStart).count();
            sliceStart = t1;
        }
        runFactories(nFactoryTotal, nConstructors, mIncome * difficultyIncomeMult());
        {
            auto t1 = std::chrono::steady_clock::now();
            perfSlices.factoriesMs += std::chrono::duration<double, std::milli>(t1 - sliceStart).count();
            sliceStart = t1;
        }
        if (!(tickTimerActive && tickElapsedMs() > CPU_TICK_HARD_MS)) {
            runNanoAssist();
            runStrategic();
            runBuilderEscorts();
            updateFightLedger();
            runResourceShare();
        } else {
            noteCpuGuard("optional support stages deferred");
        }
        {
            auto t1 = std::chrono::steady_clock::now();
            perfSlices.otherMs += std::chrono::duration<double, std::milli>(t1 - sliceStart).count();
            sliceStart = t1;
        }
        runArmy(nMex, nFactoryTotal, nCombat);
        {
            auto t1 = std::chrono::steady_clock::now();
            perfSlices.armyMs += std::chrono::duration<double, std::milli>(t1 - sliceStart).count();
            sliceStart = t1;
        }
        perfSliceSamples++;

        if (frame - lastStatusLogFrame >= 1800) {
            lastStatusLogFrame = frame;
            int bT1 = 0, bT2 = 0, bAir = 0, facBusy = 0, facQueued = 0;
            for (const UnitInfo& u : ownUnits) {
                if (u.beingBuilt) continue;
                if (isConstructionUnit(u)) {
                    bool air = defs.find(u.def) != defs.end() && defs[u.def].isAir;
                    if (air) bAir++;
                    else if (advFactoryDef >= 0 && canBuilderBuild(u.def, advMexDef)) bT2++;
                    else bT1++;
                }
                if (u.isFactory) {
                    int ncmd = cb->Unit_getCurrentCommands ? cb->Unit_getCurrentCommands(aiId, u.id) : 0;
                    if (ncmd > 0) facBusy++;
                    if (ncmd > 1) facQueued += ncmd - 1;
                }
            }
            float mCurS = (cb->Economy_getCurrent && metalId >= 0)
                              ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
            char stbuf[260];
            std::snprintf(stbuf, sizeof(stbuf),
                          "status: mex=%d/%d builders=%d/%d/%d income=%.0f bank=%.0f sites=%d busyFac=%d queued=%d army=%d attacks=%d raids=%d localRaids=%d core=%d front=(%.0f,%.0f)t%d",
                          nMex, int(metalSpotsByHome.size()), bT1, bT2, bAir,
                          mIncome, mCurS, int(pending.size()), facBusy, facQueued,
                          nCombat, attackLaunchCount, raidLaunchCount, localRaidCount,
                          coreEmergencyCount, frontAnchor[0], frontAnchor[1],
                          frontAnchorType);
            log(stbuf);
        }
        if (frame >= TICK_FRAMES && frame - lastChatFrame > 2700) {
            lastChatFrame = frame;
            char buf[1280];
            int pendE = pendingCount(1), pendF = pendingCount(2);
            float mCur = cb->Economy_getCurrent ? cb->Economy_getCurrent(aiId, metalId) : 0.0f;
            float eCur = cb->Economy_getCurrent ? cb->Economy_getCurrent(aiId, energyId) : 0.0f;
            float eInc = cb->Economy_getIncome ? cb->Economy_getIncome(aiId, energyId) : 0.0f;
            float eUse = cb->Economy_getUsage ? cb->Economy_getUsage(aiId, energyId) : 0.0f;
            std::snprintf(buf, sizeof(buf), "team=%d mex=%d mex2=%d energy=%d advEnergy=%d fusion=%d advFusion=%d conv=%d factory=%d advFactory=%d gantry=%d airFactory=%d advAir=%d naval=%d ctor=%d def=%d radar=%d jam=%d aa=%d nano=%d anti=%d nuke=%d lrpc=%d shield=%d rez=%d army=%d raid=%d enemyAir=%d m=%.0f mInc=%.1f e=%.0f/%.0f+%.0f scout=%zu/%zu diff=%d aggr=%d mode=%s",
                          team, nMex, nAdvMex, nEnergy, nAdvEnergy, nFusion, nAdvFusion, nConverter,
                          nFactoryTotal, nAdvFactory, nGant,
                          nAirFactory, nAdvAirFactory, nNavalFactory, nConstructors,
                          nDefense, nRadar, nJammer, nAA, nNano, nAntinuke, nNuke, nLRPC, nShield, nResurrect,
                          nCombat, raidCount, countEnemyAir(),
                          mCur, mIncome, eCur, eInc, eUse,
                          scoutPoints.empty() ? 0 : (scoutIdx + 1), scoutPoints.size(),
                          difficulty, aggression,
                          attacking ? "ATTACK" : "GATHER");
            // (pending counts appended below through a second short line when non-zero)
            int pendGantS = pendingCount(8), pendLrpcS = pendingCount(19),
                pendNukeS = pendingCount(18), pendAntiS = pendingCount(17),
                pendShieldS = pendingCount(21), pendFusionS = pendingCount(13),
                pendAdvFusionS = pendingCount(22), pendMex2S = pendingCount(12);
            if (pendE > 0 || pendF > 0 || pendGantS > 0 || pendLrpcS > 0 ||
                pendNukeS > 0 || pendAntiS > 0 || pendShieldS > 0 || pendFusionS > 0 ||
                pendAdvFusionS > 0 || pendMex2S > 0) {
                char pbuf[360];
                std::snprintf(pbuf, sizeof(pbuf),
                              "team=%d pending energy=%d factory=%d gantry=%d lrpc=%d nuke=%d antinuke=%d shield=%d fusion=%d advFusion=%d mex2=%d",
                              team, pendE, pendF, pendGantS, pendLrpcS, pendNukeS,
                              pendAntiS, pendShieldS, pendFusionS, pendAdvFusionS, pendMex2S);
                log(pbuf);
            }
            log(buf);
            if (perfSamples > 0) {
                char pbuf[192];
                std::snprintf(pbuf, sizeof(pbuf),
                              "perf tick avgMs=%.2f maxMs=%.2f samples=%d",
                              perfSumMs / double(perfSamples), perfMaxMs, perfSamples);
                log(pbuf);
                perfSumMs = 0.0; perfMaxMs = 0.0; perfSamples = 0;
            }
            if (perfSlices.total() > 0.0 && perfSliceSamples > 0) {
                float n = float(perfSliceSamples);
                char sbuf[380];
                std::snprintf(sbuf, sizeof(sbuf),
                              "perf slice avgMs collectMs=%.2f assignMs=%.2f facMs=%.2f armyMs=%.2f otherMs=%.2f totalMs=%.2f samples=%d mode=%d %s",
                              float(perfSlices.collectMs) / n,
                              float(perfSlices.assignMs) / n,
                              float(perfSlices.factoriesMs) / n,
                              float(perfSlices.armyMs) / n,
                              float(perfSlices.otherMs) / n,
                              float(perfSlices.total()) / n,
                              perfSliceSamples, strategyMode,
                              spendProfile.summary().c_str());
                log(sbuf);
                perfSlices.reset();
                perfSliceSamples = 0;
            }
            log(decisions.summary());
            decisions.reset();
        }
        updateCpuGuardMetrics();
    }
};

static std::unordered_map<int, std::unique_ptr<KorgAI>> g_ais;

KorgAI* getAI(int id) {
    auto it = g_ais.find(id);
    return it == g_ais.end() ? nullptr : it->second.get();
}

} // namespace korgai

KORGAI_EXPORT int init(int skirmishAIId, const struct SSkirmishAICallback* callback) {
    try {
        auto ai = std::make_unique<korgai::KorgAI>();
        ai->aiId = skirmishAIId;
        if (!ai->init(callback)) return -1;
        korgai::g_ais[skirmishAIId] = std::move(ai);
        return 0;
    } catch (...) {
        return -2;
    }
}

KORGAI_EXPORT int release(int skirmishAIId) {
    korgai::g_ais.erase(skirmishAIId);
    return 0;
}

KORGAI_EXPORT int handleEvent(int skirmishAIId, int topic, const void* data) {
    try {
        if (topic == EVENT_INIT) {
            const auto* evt = static_cast<const SInitEvent*>(data);
            if (!korgai::getAI(skirmishAIId)) {
                auto ai = std::make_unique<korgai::KorgAI>();
                ai->aiId = skirmishAIId;
                if (evt && evt->callback) {
                    if (!ai->init(evt->callback)) return -1;
                }
                korgai::g_ais[skirmishAIId] = std::move(ai);
            }
            return 0;
        }
        if (topic == EVENT_RELEASE) {
            if (korgai::KorgAI* ai = korgai::getAI(skirmishAIId)) ai->shutdownLog();
            korgai::g_ais.erase(skirmishAIId);
            return 0;
        }
        korgai::KorgAI* ai = korgai::getAI(skirmishAIId);
        if (!ai) return 0;
        if (topic == EVENT_UPDATE && data) {
            const auto* evt = static_cast<const SUpdateEvent*>(data);
            const auto t0 = std::chrono::steady_clock::now();
            ai->tick(evt->frame);
            const auto t1 = std::chrono::steady_clock::now();
            ai->noteTickMs(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
        return 0;
    } catch (...) {
        return -3;
    }
}
