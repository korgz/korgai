# KorgAI

KorgAI is a small, original skirmish AI for **Beyond All Reason** (Recoil engine), written against
the engine's public C AI interface.

Version: **0.10.3**

Short name: **KorgAI**

## What it does

- Finds its base from its own first unit (not `Map_getStartPos`, which can still be zero during AI
  init and previously made both bots walk to the same corner/build spot).
- Reads the game's unit definitions at runtime and filters to its own faction
  (`arm`/`cor`/`leg` prefix) so it never picks another faction's cheaper units.
- Discovers:
  - a metal extractor
  - a solar/wind energy building (handles BAR negative `energyUpkeep`)
  - a T1 factory, its constructor and its cheapest combat units
  - a cheap static defence turret with real weapon range
  - a radar building
- Economy scales from derived targets and a logged opening sequence:
  - **Opening build sequence (economy-first):** bot lab first, then extractors are front-loaded
    ahead of base bloat so a large map's metal spots are secured in parallel. The plan builds a
    compact early wall (4 ground towers + 2 AA) rather than a nine-tower farm, while nano towers,
    basic power/converters and advanced solar are interleaved early enough to keep construction
    spending a full bank; extractor targets run up to 27 and extra targets auto-complete on small
    maps once every available spot is claimed. The sequence is logged as `build order #...` and
    `opening build sequence complete`. Visible ground groups or danger near the base, aircraft, or
    a recently destroyed building preempt attacks for repair/AA/lane tower cover
    (`opening preempted: ...`); a temporary defence pause is not mistaken for an unreachable step.
  - metal extractors expand from map metal spots nearest the base; the opening reaches 20 and the
    post-opening target scales with income, builders and elapsed time
  - energy target scales with metal income, factory count and current danger
  - a second T1 factory is added once metal income supports it
  - constructors are mixed into the factory rhythm from the first minutes (roughly half the early
    queue) instead of waiting for a separate constructor-only phase
  - static defence and radar are derived from expansion and threat; early wall is light towers,
    with static AA deferred until after T2 unless enemy aircraft are already visible
  - **T2 timing:** the first T2 land lab is ordered around 6:30 once the opening has several
    nano towers, converters, advanced solars and light towers, and finishes near 8:30. The full T2
    construction bot (`armack`/`corack`, not the limited combat engineer) is mixed into T2
    production, with mixed-cost T2 combat units; seeing enemy heavy tech pulls the lab forward to
    the 3:00 emergency gate
  - build-power support towers (`armnanotc`/`cornanotc`) start in the opening (12 basic towers by
    T2) and then scale with income/production up to 24+; towers guard nearby unfinished
    construction first, then the nearest factory and form assist clusters. Extra towers are added
    near a nuclear silo so several towers speed silo construction together; BAR's commander
    base-builder turret (`armrespawn`/`correspawn`) and assist drones are released from guarding
    the commander and re-pointed at the nearest factory once T1 exists
  - advanced solar (`armadvsol`/`coradvsol`) is part of the opening sequence and continues scaling
    before fusion; fusion reactors (`armfus`/`corfus`) start after T2 when income supports the
    investment (roughly 160+ raw metal/s), and advanced fusion takes over late power growth
  - T2 constructors upgrade finished T1 extractors to advanced extractors (`armmoho`/`cormoho`) by
    building the T2 extractor over them at the extractor's canonical base position (correcting
    Recoil's model-midpoint `Unit_getPos` shift for off-centre Cortex models so BAR's mex-denier
    gadget accepts the order); the armed T1.5 "Exploiter" (`armamex`/`corexp`) is explicitly
    excluded because it extracts at the T1 rate
  - **Bot vs vehicle branch:** auto/default (and `bots`) builds the bot-lab branch (T1 bot lab +
    T2 bot lab); `factorytype=vehicles` forces vehicle plants instead
  - T3 gantry (`armshltx` / `corgant`) is built after T2, fusion and a large nano base exist
  - **T2 strategic buildings:** multiple fusion reactors (`armfus`/`corfus`), anti-nuke
    (`armamd`/`corfmd`), nuclear silo (`armsilo`/`corsilo`, with stockpile orders and attack-area
    launch orders) and long-range plasma artillery (`armbrtha`/`corbuzz`) are built by T2
    constructors once T2 exists and income/energy allows; anti-nuke target rises if an enemy silo
    is seen
  - **Resurrection:** T1 resurrection bots (`armrectr`/`cornecro`/`legrezbot`) are produced once and
    automatically resurrect wreckage near the base, then fall back to reclaim/repair
  - **Naval branch:** on maps with water, finds a valid deep-water shipyard site and builds a
    shipyard plus ships; naval constructor count is capped
  - **Difficulty:** fixed to **Superior** (no difficulty selector; stale option values ignored).
    **Lobby options:** `AIOptions.lua` exposes `aggression` (defensive/normal/aggressive) and
    `factorytype` (auto/bots/vehicles; auto defaults to bot labs), read through
    `SkirmishAI_OptionValues_getValueByKey()`
  - **Spacing:** manufacturing buildings reserve a clear exit apron (about 190–240 elmos around
    T1/T2/T3/air/naval factories and gantries); turrets and other structures can no longer block
    factory exits. Energy buildings (solar panels/wind turbines) do the opposite: they are packed
    tightly in compact blocks (a few elmos gap), so solar/wind farms stay dense.
  - **Wind vs solar:** reads `Map_getMinWind`/`Map_getMaxWind`. Average wind above 7 builds cheap
    wind generators (packed tightly together); otherwise it builds solar panels.
  - **Naval water check:** naval factories require real deep water (`minWaterDepth`) and a large
    open-water area (300+ elmos clear radius, mostly water at 430 elmos), so AIs no longer build
    shipyards in tiny ponds/puddles.
  - **Human ally bases:** teams without an AI controller are detected via `Team_hasAIController`;
    KorgAI keeps its buildings and extractors out of an allied human player's base area.
  - **Mirrored economy build-up:** the opening works through 7 basic generators, 11 advanced
    solars, 9 basic converters, 12 nano towers, 4 ground towers + 2 AA towers, 1 radar, up to 27
    extractors and the T2 lab. Converter steps are limited by actual energy surplus so low
    power maps do not overbuild them, and the builder market takes over after the opening.
    True power deficits still jump the queue with cheap generators; the minesweeper pseudo-builder
    (`armmlv`/`cormlv`) never inflates constructor counts. Big maps with many metal spots may add
    a second T1 factory early when metal is banked, and after T2 a third line once income and
    nano support exist; the first air plant is no longer blocked on four nanos clustered around
    the T2 lab.
- **Unit roles and counter-composition** (compact internal role table): raider / assault /
  skirmish / riot / artillery / heavy / anti-air. The scripted T1/T2/air rhythms cover the opening
  (39 / 18 / 8 orders); after that factories switch to adaptive constructor/combat selection using
  army gap, unit efficiency and the decayed **enemy composition memory** (~20–30 s half-life,
  logged as `enemy memory: ...`), so counter-mix keeps answering what was just seen after those
  units leave vision.
- **Matchup-aware fight estimate:** retreat/regroup checks use discovered unit stats — health,
  DPS, range, splash and anti-air split, plus defensive bonuses for static weapons and damage
  discounts — instead of summing raw metal cost; air strikes weight nearby AA by its actual AA
  damage. Fallback decisions log `fight estimate: ...`. Heavily damaged units already pull back to
  base for repair, and the home guard/reserve stays behind while waves push.
- **Vision/contact memory:** uses public `Map_getLosMap` / `Map_getRadarMap` (cached once per two
  seconds, safe fallback if callbacks are absent) to separate LOS-seen enemy units from radar-only
  contacts. Precision decisions (focus fire, air strike targets, LRPC/nuke target selection) ignore
  radar-only units; radar contacts still inform defence and composition memory. Enemy buildings are
  remembered for three minutes and used as scouting/raid fallback targets (`scout target: remembered`,
  `raid target: remembered`). Attack-origin history combines enemy sightings near own structures
  with destroyed-building positions and biases later tower placement.
- **Loss and attack memory:** destroyed own buildings are remembered without treating intentional
  reclaim as a loss; the attack site gets a short threat pulse, outer extractor spots are reclaimed
  first, and the next wall/AA slot can refill near the old tower or extractor instead of only
  stacking fresh cluster towers.
- **Proportional defence dispatch:** base/outer-extractor threats are compared against local
  defenders using the stats-based power estimate. Small outer-extractor raids trigger only the home
  guard and a bounded set of nearby units while the main wave keeps attacking; a threat that
  outweighs local defenders, reaches the base core, or comes within 1800 elmos of home recalls and
  **selects every combat unit** (including guards, escorts, scouts and aircraft) to defend. Base
  defence is split into fighting-group flank slots around the threat instead of one stacked blob.
  Logs `defense dispatch: local/full`.
- **Fighting groups / clustered movement:** combat units are kept in persistent squads of up to
  four (capped at six groups). Rally staging and attack approach use separate squad anchors: the
  main squad focuses the primary target while flank squads approach their own offsets around the
  target before joining focus fire, reducing single-blob splash losses and spreading engagement
  angles. Logs `squads=` in the periodic army-role line.
- **Outer-extractor defensive towers (capped):** uncovered far extractors (>1200 elmos from home)
  can get a cheap standard tower, prioritized by proximity and threat, even when the base already
  has its normal target tower count. The dedicated outer-tower count is capped by factory count and
  income (1–6, not one per extractor on large maps), skips far-extractor anchors once the cap is
  reached, and skips coverage while the home core is under direct attack. Logs
  `outer tower: <def> at (...) covers extractor (...)`; analyzer reports `outer_tower`.
- **Compact defense and ground-threat production:** base wall demand scales gently with production
  and income (pre-T2 capped at 6 ground towers), elite ground towers appear only on the normal
  every-fifth upgrade cadence, and a visible ground group near the base adds a small lane-wall
  allowance. Production constructors are stopped only while an uncovered ground force is actually
  near the base; standing static towers covering a lone raider no longer clear queues or block
  factory constructor production, and air-only attacks do not stall ground/lab production.
- **Faster construction and Moho upgrades:** T2 constructors prioritize upgrading standing T1
  extractors before routine opening construction, upgrades no longer fail a larger-footprint
  terrain relief check on an already valid extractor spot, and the first upgrades bypass the
  optional-project cushion. Successful orders log `mex upgrade: <builder> -> <mex> at (...)` and
  the analyzer reports `mex_upgrade`. T1 fodder bias is stronger once T2 land production stands
  (raider/riot bodies strongly favored for the meat-shield stream).
- **Constructor survival and queue discipline:** mobile constructors (never the commander) dodge
  nearby enemy ground units with a short 340-elmo move (or a nearby safe factory/home if already
  within 900/1200 elmos) and clear their in-flight pending site so outer expansion spots are not
  locked for 40 s or blacklisted; a constructor head on a land-lab queue is cleared with
  `COMMAND_UNIT_STOP` only when an uncovered ground force threatens the base, and queue depth
  shrinks only under real ground push rather than a single covered raider.
- **Priced builder economy / crews / escorts:** post-opening economic job scores use real
  discovered building gains (energyMake/upkeep/wind, converter capacity × ratio, extractor rate,
  fusion output) against metal + energy-equivalent cost, build time and actual travel time to
  compute a bounded payback priority instead of fixed gain guesses. Unfinished sites accept helpers
  up to a cost/build-time crew cap, only when the helper's arrival leaves meaningful work; logs
  `crew join: ...`. Far-located constructors facing a nearby visible enemy get one nearby
  uncommitted combat unit as escort (air threat prefers AA-capable units); escorts release when the
  builder returns near home or threat clears. Logs `escort assigned: ...`.
- **Combat calibration, squad roles and target priority:** a small fight ledger watches
  own and LOS enemy combat health while forces are in contact, and on disengage nudges the
  attack-retreat threshold within 1.20–1.75 (logging `fight ledger: ...`). Each combat unit gets
  one explicit per-tick role (main/local/guard/scout/raid/escort/hold) logged as `army roles: ...`,
  with escorted builders excluded from main-wave and responder pools. Focus fire scores visible
  LOS targets for actual armed danger, role (artillery/heavy/AA), damage and finishability instead
  of distance/value alone, and AA capability is checked from stats rather than only role.
- **Spend split and production targets:** the builder-market spend profile now uses real metal
  bank fill, energy fill, active-site load and visible threat ratio: a full bank raises build-power
  and army demand, a low energy reserve raises economy demand, and outnumbered home forces raise
  army/defence demand while lowering builder demand. Constructor caps scale from the global builder
  budget (65/35/55/20% shares with floors/caps) instead of fixed 32/14/30/10 constants, factory
  builder/army targets scale with those demand multipliers, and an urgent army gap prevents an
  empty factory queue from leading with a constructor. Logs periodic
  `production targets: builders=... t1ctor=... armyValue=... buildNeed=... armyNeed=...`.
- **Defence lanes, fighter intercepts and strategic targeting:** static defence seeds a layered
  approach lane (forward plus two shoulder anchors) from visible enemy forces and recent attack
  origins, putting heavy towers on the lane when available and logging `defense lane: ...`.
  AA-capable aircraft intercept visible enemy aircraft near own airspace with attack-unit orders
  (`air intercept: ...`), even while bombers are held by AA risk. Nuke target selection discounts
  clusters covered by enemy anti-nuke installations (`strategic target: nuke ...`) so missiles are
  aimed at interceptable-free high-value clusters instead of the largest guarded one.
- **Shield network:** discovers shield generators from public `UnitDef_getShieldDef` /
  `WeaponDef_isShield` / `WeaponDef_Shield_getRadius` callbacks and scores candidate anchors
  (factory cluster, economy cluster, home, threat-facing approach point) by the uncovered
  important-building value inside the shield's actual radius. Extra shields spread to uncovered
  economy/approach buildings instead of stacking on the factory, and log `shield placement: ...`.
- **T2/T3 defence tiers and value-priced AA:** discovers a medium/heavy tower tier and an
  elite T2/T3 ground tower plus an elite heavy-AA tier, escalating with T2 tech/income and
  availability (logging `defense tier: elite ...`). AA anchor demand is priced by protected
  building value and local threat; elite AA towers count correctly in AA totals so targets stop
  cleanly instead of overbuilding.
- **Allied defense support:** remembers friendly/ally static structures from `getFriendlyUnits`;
  when our own base has no threat and the main wave is not attacking, a visible enemy ground
  force attacking a nearby ally structure (within 4200 of home) draws a small nearby support
  element (up to 4 units), logged as `ally defense: ...`. Own-base defense and active pushes
  always take priority.
- **Naval group control:** water-only combat ships are handled as a separate naval group: they
  engage visible enemy ships or water-borne targets within range and otherwise patrol a water rally
  near the shipyard rather than receiving land-army targets or trying land-corridor paths. Logs
  periodic `naval group: ships=... target=... water=(...)`.
- **Range-aware stand-off:** artillery and skirmish units choose attack destinations on a
  stand-off ring based on their discovered weapon range (clamped 180–620) on their approach side,
  so they hold back behind melee/assault units instead of walking into the enemy line.
- **Anti-nuke coverage placement:** anti-nuke systems are placed at candidate anchors (factory,
  economy, home, fusion/nuke/LRPC/shield positions) scored by uncovered important-building value
  inside the estimated intercept radius, spreading extra systems instead of stacking them. Logs
  `antinuke placement: anchor=(...) score=... radius=... systems=...`.
- **Nuke saturation targeting:** when the number of ready silos exceeds the anti-nuke cover
  around a cluster, the anti-nuke discount is removed so the larger guarded cluster is worth a
  saturation volley; with too few missiles the volley still prefers an unguarded cluster.
- **Air plant retreat:** damaged aircraft pull back to the nearest own air plant (or home if no
  plant exists) and log `air retreat: <unit> hp=...% -> air plant/home(x,z)` instead of always
  heading to the land base center.
- **Critical ally resource sharing:** overflow sharing still triggers above 72% storage, and a
  critically starved ally (<15% storage) now receives a smaller emergency share when our own
  reserve is only moderate (>=50% storage) while preserving a working reserve. Logs
  `resource share: <metal/energy> <amount> -> team=<id> critical/overflow`.
- **Raid target safety pricing:** raider target scoring prices nearby enemy combat/defence coverage
  (clustered turrets/AA get extra weight) so raiders prefer safer unguarded economy over a closer
  defended extractor. Logs `raid target: chose ... danger=... score=...`.
- **Air strike target independence and strategic air priority:** air wings now attack their
  separately scored air target (nuke/economy/constructors/anti-nuke/shield generators with AA-risk
  weighting) instead of the generic nearest ground focus. Logs
  `air target: <def>#<id> at (...) riskAA=... budget=... fighters=...`.
- **Coastal defence and AA:** shipyard areas now get coastal AA coverage when enemy air is active
  (light/heavy/elite AA depending tech/income/air count), and coastal ground towers escalate to
  heavy/elite tiers under T2 tech/danger. Logs
  `coastal defense: <def>(aa/ground) at (x,z) water=(...)`.
- **LRPC strategic target priority:** LRPC batteries score visible clusters with bonuses for
  anti-nuke/nuke installations, shield generators (shield bubbles), artillery/heavy units and
  economy, plus strategic-neighbor bonuses, and log
  `lrpc target: <def>#<id> at (...) score=... guns=...`.
- **Critical repair priority:** damaged assets are scored by damage urgency plus critical value
  (shields, anti-nukes, nukes, LRPC, fusion, factories, air plants, gantry, naval yards), and
  critically damaged critical buildings preempt optional market projects for an idle builder. Logs
  `repair priority: <builder> -> <target> hp=...% score=...`.
- **Threat-aware strategic deferral:** ground enemy forces within 2200 elmos of home defer new
  gantry, fusion/advanced-fusion, LRPC and nuke projects so metal goes to defence/army first;
  logs `strategic defer: ground threat near base (...)`.
- **Fighter intercept prioritization:** air intercept scoring prioritizes enemy bombers/heavy
  aircraft and nukes over closer fighters/scouts when choosing which threat to intercept.
- **Mass enemy air triggers early T2 gate:** four or more visible enemy aircraft count as credible
  tech pressure, pulling the T2 emergency lab gate forward to 3:00 so air plants and upper AA
  tiers arrive sooner.
- **Nano tower repair fallback:** when a nano tower has no unfinished construction in range,
  it repairs damaged nearby buildings, prioritizing critical structures and heavily damaged
  targets. Logs `nano repair: <tower> -> <target> hp=...%`.
- **Forward field reclaim:** constructors standing far from home near reclaimable field
  features clear them before taking another market job; reclaim search includes the builder's
  local field in addition to the home area. Logs `field reclaim: <builder> -> feature#<id> at (...)`.
- **Value-aware resurrection priority:** resurrection bots score wreckage by distance discounted
  for unit value (cost × 1.5 capped) plus heavy/artillery role bonus, so valuable heavy/T2/T3
  wrecks are recovered before a closer cheap raider wreck. Logs `resurrect priority: ...`.
- **Queued-role balancing across factories:** factory role-portfolio totals now include combat units
  already queued in other factories (from command-queue inspection) so multiple labs do not all
  chase the same missing role and overshoot it together.
- **Air plant hold retreat:** aircraft held from a risky strike now return to the nearest own air
  plant instead of the land base center when a plant exists (home fallback), sharing the same
  nearest-plant helper as damaged-aircraft retreat.
- **T1 fodder bias after T2:** once a T2 land lab stands, T1 labs favor low-cost
  raider/riot bodies as a meat-shield stream and de-emphasize heavy/artillery/skirmish units,
  leaving high-tier damage to T2 production.
- **Energy-stalled production weighting:** when energy income is below usage or storage is nearly
  empty, factory unit selection includes energy cost in effective cost so production prefers
  low-energy units instead of draining the remaining reserve.
- **Strategic ground focus:** ground focus scoring adds strong priority for enemy shield
  generators, nuke silos and anti-nuke installations so squads open up fortified positions and
  remove strategic threats instead of only shooting the nearest armed unit.
- **Remembered-target safety pricing:** scouting/raiding fallback targets from remembered enemy
  structures now add a threat-memory penalty inside remembered enemy clusters (and bonus for
  remembered shields), so scouts prefer safer flank targets over defended extractors.
- **Scaled anti-nuke reserve:** anti-nuke stockpile targets now scale with visible enemy nuke
  silos (`8 + 3 × enemyNukes`, clamped `8–20`) and log
  `antinuke reserve: target=... enemyNukes=... stock=...`.
- **Independent naval fleet budget:** naval/hover shipyards use a separate fleet-value target
  (`max(800, income*18 + enemyNavyPower)`), so a saturated land army cap no longer stops ship
  production on water maps. Logs `naval build: fleet=.../... ships=... income=...`.
- **Independent air wing budget:** air plants use a separate wing-value target
  (`max(700, income*16 + enemyAirPower)`), so a saturated land army cap does not stop aircraft
  production. Logs `air build: wing=.../... aircraft=... income=...`.
- **T2 constructor recognition + builder-retreat task cleanup:** `isRealConstructorDef` now
  recognizes advanced constructors whose listed build options are T2 items (advanced extractor,
  shield/anti-nuke/nuke/LRPC/advanced fusion), fixing real Cortex games where `corack` was never
  produced and no Moho/fusion/strategic tech could follow. Builders that retreat from a nearby
  threat now use a short local dodge instead of a full cross-map trip home, and their in-flight
  pending site is cleared immediately so outer extractor sites are retried instead of remaining
  locked for 40 s and blacklisted.
- **Deferred obsolete reclaim (five fusion gate):** obsolete T1 solar/converters are not
  reclaimed until **five fusion reactors** are actually built. This stops the early/mid-game
  reclaim-vs-rebuild loop seen in the 2026-12-28 lost game where solar was reclaimed while
  damaged buildings were being repaired and no fusion reactor existed yet. Logs
  `obsolete reclaim: <builder> -> <building> fusion=...`.
- **Air response + air branch:** flying enemies are detected with `UnitDef_isAbleToFly`; dedicated
  AA units are produced and static AA is built when enemy aircraft are seen, or one spare tower
  appears after the T2 transition in quiet games. KorgAI detects the T1/T2 air plants from their
  build options: the first air plant starts once T2 is complete (about 9 min in a normal build),
  a second plant follows at strong income, and the advanced air plant waits for a completed fusion
  reactor. Air production opens with a bomber and a run of air constructors (which feed the ground
  economy), then mixes fighters/AA, raiders and bombers. Air strikes compare target AA strength
  with the wing size and fighter cover: risky sorties are held at home (`air strike held`), and
  losing aircraft aborts strikes for 30 s and returns surviving planes (`air strike aborted`).
  Air units join the squad/attack gate when committed so they strike together.
- **Spatial threat memory:** a decaying 400-elmo threat grid records visible enemy power. Turrets and
  AA are placed toward the strongest remembered threat direction in successive approach lines; far
  expansion spots under heavy threat are skipped, outer extractors get local turret cover, the army
  responds to attacks on outer extractors, and advancing squads detour around strong remembered
  threat clusters.
- **Repair:** idle builders repair damaged nearby units/buildings (`COMMAND_UNIT_REPAIR`) before
  reclaiming; low-energy reclaim prioritises energy-rich features.
- Builder task assignment checks that a builder can actually build the chosen def; each factory
  produces from its own build-options list, mixing roles and costs as income grows.
- Construction checks terrain/features/blockers with `Map_isPossibleToBuildAt` and places buildings
  around the base in spaced rings, skipping unbuildable metal spots. Placement is water-aware
  (water-only buildings require water; land buildings require land).
- **Reclaim:** idle builders clear reclaimable resource features (rocks, trees, etc.) near the base
  via `COMMAND_UNIT_RECLAIM_FEATURE`, freeing build space and recovering metal/energy.
- **Threat-aware defences:** turrets are placed toward the nearest visible enemy or the enemy-facing
  side of the base along successive approach lines (forward/mid/rear) instead of a blind ring around
  home, with forward turrets also covering unguarded outer extractors.
- Army uses a small state machine:
  - **gather**: combat units form up at a rally point between the base and the enemy instead of
    trickling in one by one; attack size derives from factories and extractor count
  - **defend**: if a visible enemy comes within 2600 elmos of home, the whole army turns to fight it
  - **attack**: once formed, all units focus the same visible enemy nearest the army, or march on
    the mirrored enemy start position when nothing is visible
  - **target focus**: nearby damaged/high-value targets are preferred, and AA-capable squads switch
    priority to enemy aircraft
  - **scouting/search**: when no enemy is visible, 1-2 fast raider units scout ahead and the army
    patrols across map search waypoints (enemy-side-base mirror first, then a grid sweep across the
    map) instead of standing on a dead base
  - **retreat/regroup**: if the visible enemy force near the squad outweighs it by >45%, or the
    squad drops below half its attack size, it falls back to rally; badly damaged units pull back
    toward home for repair
- Writes progress to `infolog.txt` (including `anti=`, `nuke=`, `lrpc=`, `naval=`, `rez=`, `diff=`,
  `aggr=` and an end-of-game `summary` line) and announces itself in chat once at start.
- **Structured metrics and analyzer cleanup:** lifetime counters are split into structure orders,
  factory unit orders, reclaim/repair/guard/move/stop/stockpile/launch/fight orders, structure
  losses, peak units/combat/builders/enemies/enemy-air and lifetime tick average/max, emitted as a
  single `metrics team=...` line at shutdown. Per-interval `perf slice avgMs ...` now includes the
  collection stage and per-tick averages instead of raw interval sums, and status logging starts
  after the first decision tick. `tools/analyze_log.py` parses the metrics line, perf tick/slice
  timings, the corrected full status schema (including advFusion and shield) and JSON output, and
  reports team samples, peaks, ending metrics and perf averages.
- `tools/analyze_log.py` parses one or more `infolog.txt` files offline and prints per-team peaks,
  ending stats and tuning hints (the offline tuning half of the loop).

It is a growing mid-weight bot. It is strongest on land maps; naval support is basic (one shipyard
plus ships on water maps), and the offline tuning helper is simple log analysis.

## Real-game log fixes + latest additions (v0.1.0 update)

- **Crash fixed (real log 2026-12-23):** KorgAI called
  `Feature_isReclaimable`, which exists only in newer Recoil master headers and was **not present in
  the installed engine tag 2026.09.03**. Reading that callback slot past the end of the engine
  callback struct called garbage and crashed Spring when an idle builder first tried reclaiming.
  Fix: vendored Recoil headers are now pinned to tag `2026.09.03`, and reclaim uses the older,
  supported `Feature_getReclaimLeft` + `FeatureDef_isReclaimable` callbacks.
  Never update these headers to master without checking the target engine release.
- **Task-priority starvation fixed:** real logs showed `aa=0 nano=0` because open-ended metal-spot
  expansion always succeeded before support tasks. Radar, defences, AA, energy, nano and T3 now come
  before general mex expansion, so support structures actually get built.
- **Advanced energy + T3:** advanced solar tier and T3 gantry detection/production added; factory
  production count scales with income.
- **Second real-log observations:** both bots expanded to ~18 mex, built T2, formed a 34-unit army
  and fought normally right up to the reclaim crash; no other KorgAI errors appeared in `infolog.txt`.
- **Callisto log (multiplayer disconnect):** attached log contained no Spring crash/stacktrace — it
  ended with `Disconnected, reason:, nil, nil` at frame 8647 and returned to lobby. KorgAI ran cleanly
  (low-income map: 3-4 mex, 2 factories, 5-9 army, no advEnergy/nano because income stayed low).
  Added early extra-mex expansion before optional advanced-energy/nano spending and richer periodic
  logs (`team=`, `mInc=`, `e=current/income+usage`) for tuning.
- **ABI safety note:** `SSkirmishAICallback.h` is now pinned to engine tag `2026.09.03`; do not update
  it to newer master headers unless BAR's engine version is updated too.
- **Disconnect log analysis:** another attached `infolog.txt` was a client log (`IsHost=0`, remote
  `HostIP=185.175.59.135`). It ended at frame 8647 with `Disconnected, reason:, nil, nil` and then
  `[GameEnd] lost connection to server`; there was no Spring crash/stacktrace and both KorgAI
  instances were still logging normal economy/army state. `nil, nil` means the remote host closed the
  socket without sending a reason; the host machine's log is needed for that event.
- **2v2 / team-game fix:** `getFriendlyUnits()` in Recoil returns the whole **ally team**, not just
  our own team. KorgAI previously treated allied AI units as its own, issued commands to them (which
  the engine rejects with `unit->team != team`), and stopped with `if (!assigned) break;` when the
  first idle builder was an ally's unit — so in a 2v2 one AI on each side stood still all game.
  Fixed by filtering friendly units with `Unit_getTeam() == team`, and by continuing to the next
  idle builder instead of breaking when a builder cannot perform a task.
- **Air branch added:** air plant detection (`armap`/`corap`, `armaap`/`coraap`), T1/T2 air plant
  construction thresholds, air-unit roles (fighters/AA, gunships/raiders, bombers, air scouts), and
  mixed air production alongside the land army.
- **Scouting added:** fast raiders are detached as scouts when no enemy is visible; map waypoints are
  searched systematically and the main army advances to the next waypoint after a base is cleared,
  preventing armies from parking forever at a dead enemy base.
- **Next 5 systems added:**
  - **Energy converters:** detects metal makers (`armmakr`/`cormakr`, advanced `armmmkr`/`cormmkr`) and builds them only with a durable energy surplus (energy income above usage and healthy storage), scaling up to ~6 with surplus.
  - **Outer extractor guards:** far extractors (>1200 elmos from home) without a friendly defence within 900 elmos increase the defence target and get a turret placed beside them.
  - **Raid groups:** when the main army is fighting, a small fast raider element (up to 3) splits off to hit enemy economy.
  - **Retaliatory raids:** raiders prioritise visible enemy constructors (+500 score bias) and extractors (+400 bias), or search the next map waypoint when no enemy economy is visible.
  - **Jammer + wider radar network:** detects static jammers (`jammerRadius`) and builds 1–2 near the base/threat direction from 18/s; radar target scales with factory count/extractors and extra radars are placed to cover outer extractors.
- **T2 economy added:** advanced metal extractor detection (`armmoho`/`cormoho`, excluding
  underwater variants) and upgrade of completed T1 extractors by T2 builders once the T2 lab is up;
  fusion reactor detection/build (`armfus`/`corfus`) from 40/s income; energy weighting counts
  advanced solar and fusion output.
- **Metal expansion no longer halts:** real 2v2 log showed the active bot stopping at 18 mex.
  Causes/fixes: threat map used to hard-skip any spot >1200 elmos from home with threat >350 — now
  threat is a soft scoring penalty (only the commander avoids extreme threat); constructor spot
  range raised from 9000 to 20000; idle builders now alternate metal expansion and support tasks so
  one constructor never gets stuck forever on support/energy; basic energy target scales with
  factories/income and is now capped (high income relies on advanced solar/fusion); nano placement
  retries around all factories/rings; T3 gantry placement relaxes spacing when the base is crowded.
- **v0.1.11 regression fix (resources built, factory/gantry never started):** v0.1.9 had replaced
  the proven v0.1.8 build-spot search with extra `Map_getLosMap` / `getFeaturesIn` /
  `Map_findClosestBuildSite` snapping. Real v0.1.9/v0.1.10 logs showed mex and solar placements
  still being rejected by the engine while the snapped candidates were used, and because the
  opening tried two energy buildings before the factory, the endless failed solar task starved the
  first factory forever (`factory=0`, `gantry=0`; only mex/converter resources appeared).
  Fixed by restoring the v0.1.8 placement search (ring candidates around home checked with
  `Map_isPossibleToBuildAt`, own-unit/pending/metal-spot/failed-site clearance, no engine snapping)
  and making the opening order: first mex -> first energy -> first factory -> second energy -> more
  factories. If an energy build fails, the first factory is attempted immediately instead of
  retrying solar forever. Failed mex sites are now blacklisted as well as failed ring sites, and
  failure logs include builder def/pos/distance/commands/current command and `possibleNow=`.
- **v0.1.11 pending-task self-heal:** pending tasks track their builder; if the builder becomes idle
  with no structure at the site, KorgAI logs the failure, reclaims any blocking feature now visible
  there, blacklists the site briefly and retries elsewhere. Periodic status logs also include `m=`
  (current metal) alongside `mInc=` and energy values. Mock tests include a persistent
  solar-rejection scenario proving the factory and units are still produced.
- **Bug-hunt hardening added:** metal-spot discovery retries if the map query is empty on the first
  frame instead of silently giving up; home anchor prefers the commander rather than arbitrary first
  friendly unit; unit-def result counts are bounds-clamped; health values are clamped to valid ranges;
  indentation/type cleanup for `MAX_METAL_SPOT_DIST`.

## Previous additions (v0.1.0 update)

- Role table + role-based factory mix, enemy air detection, AA unit/static response.
- Decaying threat grid used for defence placement and safer expansion.
- Nano support tower + guard/assist order; repair of damaged units/buildings; energy-aware reclaim.
- Damaged-unit retreat, lower-health/high-value focus fire, AA target priority.
- Offline mock tests now cover two scenarios: normal T1 game and a high-income + enemy-air +
  damaged-base scenario (verifies AA, nano guard, T2 and repair paths).

## Earlier audit fixes (v0.1.0 update)

- Base position now comes from the commander unit (fix for two bots walking to the same place).
- Faction filter fixes Cortex/Legion players picking Armada units.
- Real armed check uses max weapon range, so solar/radar are not mistaken for turrets.
- Negative energy upkeep solar detection.
- Pending construction radius reduced so neighbours do not satisfy tasks.
- Under-construction structures counted; map build check added; factory facing parameter fixed.
- Added radar, dynamic energy/defence/factory targets and grouped army state machine.

## Files

- `src/korgai.cpp` — core AI implementation (own code, C++17), with subsystem headers `korgai_catalog.h`, `korgai_placement.h`, `korgai_economy.h`, `korgai_production.h`, `korgai_defense.h`, `korgai_military.h`, `korgai_grid.h`, `korgai_planner.h`, `korgai_perf.h`
- `data/AIInfo.lua`, `data/AIOptions.lua` — engine metadata and lobby options
- `third_party/recoil/` — vendored RecoilEngine AI interface headers pinned to engine tag
  `2026.09.03` (GPL-2.0+); only used to compile
- `tests/mock_test.cpp` — offline smoke test with a fake engine callback
- `build.sh` — builds Linux `libSkirmishAI.so` and Windows `SkirmishAI.dll`
- `tools/install.ps1`, `tools/Install.bat`, `tools/install.sh` — installer helpers
- `tools/analyze_log.py`, `tools/package.py` — offline log tuning report + zip packager
- `IMPLEMENTATION_PLAN.md` — staged rewrite/improvement checklist
- `dist/KorgAI/0.10.3/` — built AI files
- `dist/korgai-v0.10.3.zip` — ready-to-transfer Windows package

## Install on Windows

1. Close BAR completely.
2. Extract `dist/korgai-v0.10.3.zip` somewhere.
3. Double-click **`Install.bat`**.

The installer finds BAR automatically in `%LOCALAPPDATA%\Programs\Beyond-All-Reason`,
`Program Files`, and common custom paths such as `C:\Games\Beyond-All-Reason` / `D:\Games\Beyond-All-Reason`.
It copies KorgAI to the newest engine under:

```
<BAR>\data\engine\<engine>\AI\Skirmish\KorgAI\0.10.3\
```

It also turns off the lobby's "Simple AI list" (creates `devmode.txt` and sets
`simpleAiList = false` in `data\LuaMenu\Config\IGL_data.lua`) so custom AIs are shown.

If BAR is somewhere unusual, pass the folder to `Install.bat` (or drag it onto the batch file):

```bat
Install.bat "C:\Games\Beyond-All-Reason"
```

Or run from PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1 -BarRoot "D:\Games\Beyond-All-Reason"
# or choose a specific engine:
powershell -ExecutionPolicy Bypass -File .\install.ps1 -BarRoot "C:\Games\Beyond-All-Reason" -Engine "recoil_2026.09.03"
```

The installer searches nested extraction folders and already-installed KorgAI folders too, so a
zip extracted with an extra wrapper folder still works. If auto-detection fails, it asks for the
BAR folder instead of closing immediately. Extract the whole zip first — do not double-click
`Install.bat` from inside the Windows zip preview.

Manual install: copy the whole `KorgAI\0.10.3` folder (containing `AIInfo.lua`, `AIOptions.lua`,
`SkirmishAI.dll`) to:

```
<BAR>\data\engine\<engine>\AI\Skirmish\KorgAI\0.10.3\
```

Do not copy the files directly into `AI\Skirmish\` and do not put `0.10.3` directly under
`AI\Skirmish\` — it must be inside the `KorgAI` subfolder. For example:
`C:\Games\Beyond-All-Reason\data\engine\recoil_2026.09.03\AI\Skirmish\KorgAI\0.10.3\AIInfo.lua`.
Then turn off **Settings > Developer > Simple AI list** (or create `data\devmode.txt` first to see
the Developer tab).

Start BAR -> Skirmish or Host battle -> **Add AI** -> **KorgAI v0.10.3**.

**Version check:** the new `infolog.txt` must show `Skirmish AI <KorgAI v0.10.3-0.10.3>`;
startup lines include `mex2=`, `air=`, `conv=`, `jam=`, and periodic status lines include `m=`,
`mInc=`, `scout=` and `raid=`.

> Only the host needs KorgAI installed. After a BAR engine update, the engine folder is replaced;
> run `Install.bat` again.

## Build from source

Linux:

```bash
./build.sh                    # builds .so with g++ and .dll with Zig
./test.sh                     # optional: mock run
```

Requirements: `g++` with C++17 and Zig (install with `pip install --user ziglang`; invoke via
`python3 -m ziglang c++`).

The Windows DLL is cross-compiled with Zig and links only against Windows system CRT DLLs.

## How it decides (short version)

Every second (`TICK_FRAMES = 30`):

1. Collect friendly units, classify them from their unit defs, collect visible enemies.
2. Retire completed/timed-out build tasks.
3. For each idle mobile builder (constructors first, commander after), evaluating at most 24
   builders per tick with a rotating cursor:
   - walk the logged 71-step opening sequence (lab, extractor/solar interleave, light towers,
     converter, radar, advanced solar, nano towers and 20 extractors; T2 lab has priority at the
     6:30 gate once several nanos/converters/advanced solars/towers exist);
   - while the T2 lab is pending, nearby builders and nano towers assist it;
   - after the opening: expand metal spots (soft threat penalty, heavy-threat spots skipped),
     scale power/converters/nanos with actual income and energy surplus, order support buildings
     (fusion, anti-nuke, nuke silo, LRPC, radar, Moho upgrades, jammer, defense/AA), then repair
     damaged units/buildings and reclaim features with metal/energy-need weighting.
   - Resurrection bots try wreckage first before falling back to usual builder/reclaim tasks.
4. Each factory keeps a rolling order queue: up to 4 units on land/naval factories and 6 on air
   plants. T1 bot labs follow the opening rhythm (roughly half constructors, mixed raider/riot/
   assault/skirmish combat), T2 bot labs mix constructors with artillery/assault/heavy/AA, and
   air plants open with a bomber and air constructors before mixing fighters/raiders. Command
   queues are inspected (`-defId` ids) so slots advance cleanly and limited combat-engineer
   builders are not mistaken for full constructors. Nano towers, the base-builder pad and assist
   drones guard/assist the nearest reachable factory. A small scripted home guard stays near the
   base while the main army pushes, and factories pause constructors for combat if enemies reach
   the base.
5. Combat units form at the rally point, then attack as a squad with focus fire, threat-aware
   detours, retreat when outgunned or heavily damaged, and switch to home/outer-extractor defence
   if an enemy approaches. Reinforcements and air groups gather at the rally point and push in
   batches (air-heavy waves wait for at least 4 aircraft) instead of trickling in one by one.
   Strategic silos queue stockpile orders and attack-area launches.

Construction sites are chosen in rings around the start position, avoiding water, existing units,
pending sites and unclaimed metal spots. Chosen positions are pre-snapped to Recoil's 16-elmo
`Pos2BuildPos` grid before validation and before sending the command (BAR's Lua build-command
gadgets compare command positions to the snapped buildee position). Metal spots come from BAR's
`mex_count`/`mex_xN`/`mex_zN` GameRulesParams when published by the API Resource Spot Finder, with
the map callback as a fallback. If a build command still fails, the task is detected, the site is
blacklisted and the builder retries elsewhere; energy placement failures can never starve the
first factory.

- v0.1.12 build-placement compatibility fix: pre-snap every non-factory build order to Recoil's
  `Pos2BuildPos` grid before validation and issue it, so BAR gadgets (`Deny Invalid Mex Orders`,
  `Overlapping build assist`, `Builder buggeroff`) see the same position as the engine's actual
  buildee and do not rewrite/stop the builder's queue mid-build. Use BAR's
  `mex_count`/`mex_xN`/`mex_zN` GameRulesParams for exact metal patch centres (fallback to
  `Map_getResourceMapSpotsPositions`), skip stunned builders and the initial commander/base-builder/
  drone spawn window, keep failed sites blacklisted much longer while skipping adjacent ring slots,
  and wait for neutral nanoframes before declaring a task failed. Added richer diagnostics: key def
  names, roster at frame 0/360, task-active command/position lines, and failure lines with nearby
  friendly/neutral/enemy units + features. Mock tests include a snapped-order assertion.

- v0.1.13 critical scheduler fix (found in v0.1.12 real log): `assignBuilderTasks` called
  `doExpand()`/`doSupport()` unconditionally after opening logic and overwrote the `assigned` flag.
  This issued a second mex/converter command to the same commander in the same tick, replacing the
  just-issued solar/bot-lab command and leaving stale pending tasks that later failed and caused
  zig-zag walking. Opening tasks now cannot be overwritten; a builder with an active pending task is
  never assigned again; converters require an actual power generator; non-core placement clearances
  and first ring radius were tightened so solar/lab/converter/defences cluster close to the
  commander/home with minimal walking. Mock engine now simulates non-shift build-order replacement.

- v0.1.14 gameplay fixes and feature completion (from the v0.1.13 real log + screenshot feedback):
  - **Wrong T2 mex detected:** the old selection picked the cheapest extractor costing >1.5x T1,
    which was BAR's armed T1.5 "Exploiter" (`armamex`/`corexp`, still only T1 extraction), not the
    real T2 `armmoho`/`cormoho`. Selection now requires a genuinely higher extraction rate, so
    T2 constructors upgrade T1 mexes to Moho; failed upgrade sites are skipped for 40s.
  - **Wrong T2 constructor detected:** factory-plan selection picked the cheapest builder option
    (`armfark`/`corfast`, a combat engineer limited to a handful of T1 utility structures), so
    fusion/moho/anti-nuke/nuke/LRPC could never be built and only one tech unit did everything.
    Constructors are now scored by strategic build capability/breadth, selecting `armack`/`corack`.
  - **Constructor count inflation fixed:** tick status `ctor` previously counted assist drones and
    base-builder pads; `isConstructionUnit` + `buildOptionsKnown` now exclude drones/pads/effigies/
    resurrect bots and empty-build-list units can never receive construction orders. Counts scale
    with income (T1 up to 5, T2 up to 6) and per-factory queue inspection prevents duplication.
  - **Base builder turret + assist drones:** `armrespawn`/`correspawn` and assist drones initially
    guard the commander; once a factory exists they are re-pointed (with guard-target check to
    avoid spam) to the nearest reachable factory/construction work. Base builder range is respected.
  - **T2 strategic buildings:** fusion reactors, anti-nuke, nuclear silo (stockpile + attack-area
    launch), LRPC, advanced converter, and resurrection bot production/use added; fusion/anti/nuke/
    LRPC share high-priority support slots before endless Moho upgrades.
  - **Factory spacing/exit room:** T1 lab 230, T2 lab 300, gantry 430, air plants 240/300, large
    buildings never relax below 65% clearance; fixes advanced lab spawned next to another lab and
    big units stuck on exit.
  - **Naval/water:** water detection, water-aware placement, shipyard + ship production on maps
    with water; **lobby options:** aggression + factorytype in `AIOptions.lua` (difficulty fixed
    Superior); **tuning:** structured
    end summary + `tools/analyze_log.py`; **energy target cap** prevents 40+ basic solars at high
    income; **threat grid** now also drives approach-line turrets, outer-mex army response, and
    route detours; **reclaim** weights energy/metal by current need.
  - **Mock test bugs fixed:** factory orders no longer produce duplicate ground-order units, fake
    factory command queues return real queued defs, and regressions cover armfark-vs-armack, empty
    build lists, base/drone guard reassignment, fusion/nuke/anti/LRPC, resurrection, naval, options.

- v0.1.15 fixes from the v0.1.14 3v3 log and feedback:
  - **Cortex Moho fix:** Recoil's AI `Unit_getPos` returns model `midPos`, and Cortex `cormex`/
    `cormoho` models are off-centre; v0.1.14 sent the upgrade command at the shifted midpoint, which
    BAR's `Deny Invalid Mex Orders` gadget rejected instantly (1043 logged failures across all
    Cortex teams, zero Moho upgrades). Extractor positions are now mapped back to their canonical
    metal-spot/base position, so `cormoho` upgrades at the exact existing mex position.
  - **3v3 allied metal-spot races:** `isSpotClaimed` now includes extractors belonging to allied
    teams (and visible enemy extractors), not just the AI's own units/pending tasks, preventing
    duplicate `armmex`/`cormex` orders on spots an ally already holds.
  - **Failed-site reclaim spam:** upgrade tasks no longer reclaim unrelated nearby debris, and
    blocking-feature reclaims are rate-limited per feature (1 hour game-time cooldown) with cooldown
    logging, eliminating repeated `reclaiming blocking feature` entries.
  - **Bot vs vehicle factories:** land factory selection no longer always prefers `*lab*`. A
    per-AI stable hash picks bots or vehicles (matching T1/T2 branch), with new lobby option
    `factorytype` (auto/bots/vehicles). Fixes previous all-bot games.
  - **Larger factory output:** T2/T3 land factories queue up to 5 orders (instead of 2) and keep
    producing their mixed constructor/role composition continuously; air/naval queue up to 3.
  - **Nano tower clusters:** support towers scale to four and cluster together, starting new
    clusters near strategic buildings (nuke silo/anti-nuke, gantry, T2 factory, LRPC, fusion);
    extra towers are added around a nuclear silo so up to four can assist its construction at once.
    Towers guard nearby unfinished construction first, then the nearest factory.
  - **Mock coverage:** added Cortex midPos/denier regression, vehicle-branch selection, allied mex
    spot avoidance, nano-cluster assertion, and failed-site/queue checks.

- v0.1.16 fixes from the v0.1.15 Supreme Isthmus 3v3 log + screenshot feedback:
  - **Factory exit block:** a turret placed right in front of a T2 factory trapped produced units;
    manufacturing buildings now reserve a clear exit apron and never relax that clearance.
  - **Tight energy farms:** solar/wind placement uses a dense grid-like ring scan so energy
    buildings pack right next to each other, while keeping factories clear.
  - **Small pond naval bases:** water detection now requires deep water and a large open-water
    area; tiny ponds are rejected instead of trapping a shipyard.
  - **Map wind:** wind speed is read from the map; average wind > 7 selects packed wind turbines,
    otherwise solar panels. Wind values are logged at init.
  - **Faster eco:** early metal-extractor expansion gets priority; energy/advanced-solar/fusion
    thresholds are lower and targets larger; converters scale to 10 with surplus power; nano
    support towers start earlier and scale higher. `armmlv`/`cormlv` minesweepers are no longer
    counted as constructors or assigned constructor tasks.
  - **Group attacks:** newly produced land/air reinforcements stage at the rally point and launch
    together as a wave after reaching a batch size (air wave minimum 4), instead of running to the
    enemy alone one by one.
  - **Human ally base:** human-controlled allied teams are detected and KorgAI avoids placing its
    buildings/extractors inside their base area.
  - **Mock coverage:** added wind selection/packing, tiny-pond rejection, human-base avoidance,
    factory exit-apron distance, and updated all 14 scenarios.

- v0.1.17 eco build-order fix (from the v0.1.16 Comet Catcher 2v2 log): KorgAI had only 2 power
  plants at 1.5–6 minutes while sitting on a big energy deficit, because early metal extractors,
  extra factories and long constructor walks were prioritized ahead of energy. The build order is
  now **power first**: after the opening mex/factory, builders fill an early generator farm
  (6 solar / 4 wind), any real power deficit builds cheap generators before other tasks, then
  metal expansion, extra factories and T2. Converters are built in larger runs (up to 14) before
  optional radar/defence, and converter priority is biased higher while surplus power exists.
  Added an early-eco regression scenario asserting 7 power plants by ~1200 mock frames.

- v0.1.18 base-order / defence fix (from the v0.1.17 2v2 log):
  - **No defences bug:** KorgAI had `def=0 aa=0 nano=0` for the whole 11-minute game — the heavier
    eco priority always satisfied a builder task inside `doSupport`, so turrets/AA/nanos/radar were
    never reached. Base defence, AA and build towers are now guaranteed priority blocks in the main
    builder loop, and support tasks rotate explicitly (eco / strategic / mex upgrades).
  - **One land lab, T2 near it:** `desiredFactories` no longer builds a second T1 lab at 12/30/55
    income (only extra labs at 150/320+ late game). T2 lab placement now prefers a spot right beside
    the single T1 lab (and its nano/defence coverage).
  - **Base build towers instead of factory spam:** after the first lab, KorgAI builds a nano tower
    near it, then builds more tower clusters as income/T2/strategic buildings grow (up to 12).
  - **Anti-air + anti-swarm laser towers:** every AI with a lab now builds at least one base AA
    tower (`armrl`/`corrl`) and one laser tower (`armllt`/`corllt`) before T2; both scale with
    base/income/enemy air (desired defence 2+, AA 1–4) and the first towers form a ring around home
    rather than sitting only far toward the enemy.
  - **Support no longer starves tech:** doSupport cycles eco / strategic / Moho-upgrade turns so
    fusion/anti-nuke/nuke/LRPC and Moho upgrades still happen.
  - **Mock coverage:** early-eco scenario now also requires 1 laser tower, 1 AA tower and 1 nano;
    high-income scenario checks T2 lab is within 820 elmos of the T1 lab and builds 12 nano towers,
    4 defences, 2 AA and 14 converters. All 15 scenarios pass.

- v0.1.19 build-order and defence mix tuning:
  Reference games showed **one T1 lab**, mixed light laser towers with medium/heavy anti-swarm
  towers (`armbeamer`/`corhllt`), many nano towers, strong advanced-solar scaling and metal makers,
  with T2 labs delayed. KorgAI now:
  - mixes in a **secondary heavy/anti-swarm tower** after the first 2 light laser towers
    (Arm `armbeamer`, Cortex `corhllt`/next cheapest heavier non-AA static tower);
  - scales `def` target much higher: `3 + nMex/2 + income/25` (up to +6) plus danger/far-mex
    bonuses, so base turret count tracks base size rather than staying at 2–4;
  - scales nano build towers up to **16** with earlier income thresholds and T2/strategic bonuses;
  - scales advanced solar earlier (`8/16/28/42/60/85/120` income tiers, up to 7) and trims late
    basic solar count so power growth shifts to advanced solar/fusion;
  - keeps the single T1 lab → base nano → AA + laser tower → T2 beside the T1 lab order from
    v0.1.18.

- v0.1.20 long-game scaling from 44–57 minute reference games:
  - Late-game builds are dominated by huge **nano-tower farms** (24–167 towers by 40+ min),
    **advanced solar** (15–52), **metal makers** (8–36), **fusion** (5–16), **defence** (LLT/HLLT/
    beamer/AA, 20–40+), **nuclear silo spam** (8–34 in the largest games), **LRPCs** (1–12) and
    **gantries** (1–23), plus air strike waves of 6–118 bombers massed after failed strikes.
  - KorgAI scaling caps raised for long games: nano towers up to 80 (income + factory + T2 +
    strategic bonuses), converters up to 40, advanced solar scaling up to ~25 tiers, fusion up to
    ~15, nuke silos up to 20, LRPCs up to 8, gantries up to 8, air plants up to 4, advanced air
    plants up to 3, shipyards up to 3, land factories up to 4 on very high late income, and
    AA/defence scaling with base size and income.
  - **Mass waves/raids:** land attack waves scale up to 12-unit batches; air groups mass larger
    waves with factory count (up to 12 aircraft before striking); raid detachments scale up to 8
    units late game.
  - High-income mock scenario now builds 28 nano towers, 38 converters, 10 advanced solar,
    4 fusion reactors and 3 nuke silos in the same test duration; all 17 scenarios pass.

- v0.1.21 bug-check pass (code review + clang-tidy + two new regression scenarios):
  - **Neutral nanoframe pending bug fixed:** BAR marks fresh nanoframes neutral until ~5% built;
    `getFriendlyUnits()` hides them. `cleanupPending` previously treated a neutral nanoframe as a
    completed structure, erased the pending task, and the hidden nanoframe was not counted in
    `nX` — so another idle builder could start a duplicate lab/T2/expensive building. Pending tasks
    now stay alive while a neutral nanoframe exists, and active expensive builds are no longer
    dropped by the 2-minute pending timeout.
  - **Discovery race fixed:** `discoverMetalSpots` could run before the commander/base existed
    (when `discoverDefs` returned early), sorting spots from map corner 0,0 and marking scanning
    complete. Metal spots now scan only after base/faction discovery succeeds.
  - **Commander detection hardened:** effigies (`comeffigylvl1`, etc.) also contain "com" and could
    be selected as commander/faction anchor if listed first, giving home position `(0,0)` / wrong
    faction prefix. Base/faction now come from `armcom*/corcom*/legcom*` units, ignoring effigies.
  - **Pending/telemetry radius tightened:** same-structure completion radius 40 → 24 elmos
    (tightly packed wind turbines can be 32 apart), neutral detection separate; maps pruned for
    failed-site reclaims and nuke launch timestamps.
  - **Regression tests:** added commander-detect (effigy listed first) and neutral-nanoframe
    pending (two idle builders, only one lab order) scenarios — 17 scenarios total pass.

- v0.1.22 implemented from long-game reference logs:
  - **Advanced construction turrets (`armnanotct2`/`cornanotct2`/`legnanotct2`):** detected when T2
    constructors can build them, placed in the same nano clusters, and prioritized separately
    (up to 24) after T2 exists; both T1 and T2 towers are counted/scaled together for build power.
  - **Radar scaling:** radar target now grows with late-game income (up to ~11 radars) instead of
    stopping at 3.
  - **Air superiority mix:** air factories now keep some fighters in production even when no enemy
    aircraft are currently visible (every 4th air unit), while still switching to heavier AA when
    enemy air appears.
  - **Mass nuclear volleys:** silos now delay/fire together as a volley against the highest-value
    visible enemy cluster (targeting economy/nukes/extractors with bonus weight), sizing the
    volley to overwhelm nearby visible anti-nukes (1–4 missiles, timeout fallback), rather than
    each silo firing independently at the nearest enemy.
  - High-income mock scenario now also verifies 3 advanced construction turrets are built.

- v0.1.23 additional long-game findings implemented:
  - **Secondary medium/heavy anti-air tower mix:** light AA towers first, then a heavier AA
    tier (flak / medium AA / SAM range depending on faction) mixed in every third tower and more
    often under enemy air presence.
  - **Late-game T2 factory scaling:** a second T2 land lab at 150+ income and a third at 320+
    income (matching long games with multiple T2 production lines), while early game remains one
    T1 lab.
  - **Jammer network scaling:** up to 4 jammers with income instead of 2.
  - **Air strike targeting:** air groups now pick their own target instead of sharing the land
    army's focus — favouring visible nukes/economy/extractors/constructors, avoiding clusters with
    nearby enemy anti-air and enemy aircraft; land units keep the existing focus logic.
  - High-income mock scenario now also verifies a heavy AA tower is built alongside base AA.

- v0.1.24 advanced radar support from long-game findings:
  - Detects a larger/advanced radar tier (e.g. long-range radar with 1.5x+ cost and higher radar
    radius than the cheap radar) and starts building it once 2 radars exist and income is 50+,
    while radar count still scales with income. Mock high-income scenario now verifies both the
    cheap and advanced radar are built.
  - Fixed one-tick bulk ordering so tower-type selection accounts for pending (not only completed)
    defense/AA/radar units, ensuring mixed light/heavy towers are queued correctly.

- v0.1.25 from Supreme Isthmus 2v2 logs:
  - **Energy starvation:** emergency power now also triggers on a real income-vs-usage deficit
    instead of stopping at the underestimated desired energy target; wind/solar targets scale
    faster with factories/income and the first metal converter is allowed once energy is near
    balance (not only on strict surplus).
  - **Support starvation fixed:** base support tasks (economy, nano towers, AA/defence, strategic
    buildings, T2 extractor upgrades, radar/jammers) now rotate fairly instead of a fixed chain
    letting one unmet target starve radar/converters/Moho upgrades for the whole game.
  - **T2 lab placement:** T2 now prefers a site inside existing/pending nano-tower build range
    (with the T1-lab fallback retained).
  - **Island/sea expansion:** detects hover plants and hover constructors, builds them on water
    maps, and sends hover/naval constructors to claim island metal spots across water while
    land-only builders skip those spots.
  - **Air fixes:** added missing Cortex (and Arm seaplane/Legion) aircraft roles so Cortex air
    plants build fighters/bombers instead of spamming light scouts; air plants start earlier when
    enemy aircraft are visible, before optional T2 tech.
  - Mock suite now includes island-expansion and Cortex-air regressions (19 scenarios).

- v0.1.26 economy/production scaling from a second look at the 2v2 logs (opponents reached
  40-300+ metal/s and 30-100+ units while KorgAI stayed near 35 metal/s and few units):
  - **Factory scaling fixed:** land factory targets now count actual T1/T2 land labs instead of
    every factory-type building. Extra T1 labs at 60/140/260/420 income, T2 labs at
    90/200/360/600, earlier scaling air/naval plants, and bigger production queues.
  - **Metal expansion:** income/constructor-driven metal spot target, more constructors early,
    BFS land-reachability so land builders skip islands but still use connected land/isthmus
    routes, island spots claimed by hover/naval/air/amphibious constructors, and T2 Moho
    upgrades weighted higher with longer range.
  - **Energy/converters:** wind generation scales with production and converters (up to 160
    turbines on windy maps), converters scale up to 60 (mostly cheap basic makers plus some
    advanced), advanced solar is reduced on windy maps, and expensive fusion/nuke/LRPC/gantry
    projects are delayed until income supports them instead of draining early scaling.
  - **T2 placement & water plant timing:** T2 lab tries every nearby nano-tower anchor to stay in
    build range; hover plant (preferred) and shipyard wait until income can support them.
  - Mock suite now 20 scenarios with a dedicated scaling regression (30 mex, 3 T1/3 T2 labs,
    wind/converters, 400+ mobile combat units) and per-factory mock production timing.

- v0.1.27 bug fix + hardcoded meaningful opening from the new 2v2 logs:
  - **Critical power bug fixed:** the Arm AI matched `*win` inside the cost-1 `armpw_wings`
    attachment and selected it as its wind generator, so it built zero real power plants all game.
    Energy buildings are now detected from actual wind/negative-upkeep/energy-make definitions
    (exact name suffix + health guard only as fallback).
  - **Hardcoded early start:** T1 lab first; 2 solar panels bootstrap (energy-free) then 4 cheap
    generators; first nano; constructors claim early mexes; 1 AA + 1 defense; first converter;
    early air plant; 3rd/4th defense tower; radar; second nano; emergency power still jumps queue.
  - **No T2 rush:** T2 lab is locked until 6 minutes, 35+ income and the basics exist (air plant,
    radar, first converter, 4 defensive towers, 8+ mobile combat units). Extra T1 labs moved to
    140/300/500/800 income; first constructor target is 1 so the first combat unit arrives early.
  - Mock suite now 21 scenarios, adding an Arm wind-detection regression (`armpw_wings` decoy) and
    an opening regression (basics by 3 min, zero T2 labs before the 6-minute gate).

- v0.1.28 difficulty hard by default and actually stronger:
  - **Default is now hard** in the engine code (missing option or unknown value also falls back to
    hard), in `AIOptions.lua` (`def = 'hard'`, menu name "Hard (Default)"), and accepts `hardest`/`3`
    aliases. No more accidental normal-difficulty games with old clients.
  - **Difficulty now applies to every scaling decision:** hard uses a 1.30x effective-income
    estimate (up from 1.15x, normal 1.0, easy 0.80) for expansion targets, factory thresholds,
    constructor/production targets, support/defense/AA/radar/nano/converter scaling, while still
    using real resources (no resource cheats). Hard also commits to army pushes with a 15% smaller
    attack-group threshold; easy gathers 15% larger groups.
  - Mock scenario 1 now asserts the default logs `difficulty=hard` / `diff=2`; option test still
    verifies explicit overrides.

- v0.1.29 single fixed **Superior** difficulty:
  - Removed the `difficulty` lobby option entirely; KorgAI always runs Superior (1.30x effective
    income decision scaling, 85% attack-group threshold, no resource cheats).
  - Startup log now prints `difficulty=superior`; status keeps `diff=2` for log tooling.
  - Stale `difficulty=easy/normal/hard` option values are ignored; mock tests verify both default
    and ignored-stale-option cases.

- v0.1.30 dedicated worker roles + extractor scaling fix from the latest 2v2 log:
  - **Worker roles all game:** after the opening basics each constructor keeps a persistent role
    from a fixed pattern (Extractor/Power/Converter/Support; ~44% extractors). Water/air/hover/naval
    constructors are always Extractors. Extractor workers continuously claim unclaimed metal spots
    ASAP (then Moho upgrades), Power workers keep generators coming against the scaling energy
    target, Converter workers build makers continuously (or power when energy is short), and
    Support/commander cover defence/radar/air/factories/strategic.
  - **No cross-map island treks:** island preference changed from a flat -8000 bonus to a 0.60x
    distance multiplier, so nearby land spots are taken first and constructors stop walking 7000+
    elmos to far islands while home spots are open.
  - **Vehicle constructor fix:** vehicle plants now choose the fast land armcv/corcv over the slow,
    expensive amphibious armbeaver/cormuskrat (amphibious is still used if it is the only option).
    T1 constructor target scales faster (2-9) and T1 factory queue depth 2 alternates
    constructor/combat instead of burying constructors behind four combat orders.
  - **Opening deadlock fix:** the first constructor builds the nano tower, while the commander can
    build air plant/radar/defenses/converter without waiting for nano; previously the commander
    could not build nano and all post-converter support stalled.
  - Mock suite now 22 scenarios, adding a worker-role/vehicle-factory test (20 mex claimed, land
    armcv chosen, zero amphibious decoy builds, plus power/converter/nano/air/radar/defenses).

- v0.1.31 economy/base/air-defense overhaul from the 18-minute 2v2 log (income stalled at ~150
  vs opponent 280+, one nano tower all game, zero adv-solar/fusion, only 2 AA towers, enemy waves
  of bombers and late nukes):
  - **Base crowding/placement fixed:** dense third placement pass, wider fallback radii for
    nano/AA/defense/radar/converter, all-building nano anchors + base fallback, larger generator
    spacing (no wedged constructors), and slope/footprint height checks so builders stop trying
    cliffs/hills. Commander is restricted to base support near home and supports no longer chase
    expansion.
  - **Energy plan rebuilt:** wind count capped (~32), Power-role workers now build compact advanced
    solar and fusion reactors early (fusion from ~75 effective income, adv-solar scaling to 30),
    converters/energy roles separated, and Support workers skip economy tasks.
  - **Moho/extractors:** T2 builders prioritize Moho upgrades; T2 extractor workers alternate new
    spots and Moho upgrades; failed mex sites blacklisted 10 min; far suicide spots limited to 6 km;
    air/hover/naval constructors stay on extractor duty and water-map air factories make 2
    constructors. Resource overflow is shared with a poorer allied AI.
  - **Strict late-tech gates:** second T2 lab requires fusion>=1 + nano>=4 + 130 income (3rd/4th
    more); T3 gantry requires fusion>=2 + nano>=6 + 150 income; LRPC requires fusion>=1 + nano>=6;
    nuke requires fusion>=2 + nano>=8; anti-nuke is built before fusion/LRPC/nuke.
  - **Air defense scaling:** AA target grows with extractors, income and enemy air; heavy AA mix;
    air factories spend 2/3 output on fighters when enemy air is seen (1/3 peacetime), ground
    factories up to 2/3 mobile AA under heavy air; nano target scales to 48.
  - Mock suite now 23 scenarios, adding a fusion-blocked gates test (1 T2 lab, 0 gantry, 0 fusion,
    but 17 nanos, 22 defenses and 11 AA towers built).

- v0.1.32 matched opponent build-turret/fusion ramp:
  - Analyzed placed counts: opponent teams reach 15-21 nano towers on one side and 45+ on the
    other by ~11.5 min, first fusion at ~7.4 min (more later), 16-18 AA towers, 9-27 radars,
    8-18 advanced solars and 12+ advanced converters.
  - **Nano ramp:** support share raised to 5/16 workers; desired nanos start at 4 + 2x production
    buildings and scale through income thresholds to 60 (fusion reactors add +2/+2); support
    rotation devotes two slots to nano construction.
  - **Power sequence:** Power workers build 2 solar -> 6 cheap basics -> advanced solar from 22
    effective income (up to 34) -> fusion from 85 effective income after 2 adv solars -> remaining
    fusion/adv/basic power. Fusion target scales to 12 reactors.
  - **AA/radar/air:** AA target remains aggressive (2 + mex/4 + income/35 + enemy-air bonus), radar
    target up to 28 (income/30 + mex/5), heavy AA mix, 2/3 fighter air output and up to 2/3 mobile
    AA under enemy air.
  - **Stricter resource gates:** second T2 lab needs fusion>=1 + 6 nanos + 130 income; 3rd/4th
    need 2/4 fusion + 12/20 nanos; T3 gantry needs fusion>=2 + 10 nanos + 170 income; nuke needs
    fusion>=2 + 8 nanos. Anti-nuke remains first in strategic priority.
  - Mock scenarios still 23; gates test now reaches 29 nanos, 22 defenses and 11 AA towers without
    fusion while keeping 1 T2 lab and zero T3.

- v0.1.33 commander safety + hill avoidance:
  - Commander build sites are restricted to low ground within 750 elmos of home; high terrain
    (>70 above home elevation) is rejected, so it no longer marches onto cliffs/hills.
  - Added commander stuck-walking detection: if the commander has a build command, is outside
    build range of its site and moves <8 elmos for 8 seconds, the task is cancelled/blacklisted
    and the commander is ordered back to base (`commander recalled` log line).
  - Added footprint height-variation slope rejection and a 24th mock hill scenario (steep hill
    near base: zero hill orders, base still builds).
  - Advanced T2 land constructors now preferentially take Support/Extractor roles so they handle
    Moho upgrades, anti-nuke, LRPC and other strategic buildings instead of economy tasks; LRPC
    placement fallback widened to 3200 elmos.

- v0.1.34 fixed commander stuck-recall regression from the v0.1.33 log (repeated
  `commander recalled: stuck walking` every 8 s while building solars):
  - Stuck detection no longer relies only on pending tasks (which are removed once a nanoframe
    exists). A commander is considered working when it is within build range of any unfinished or
    damaged friendly structure, its current negative-id build command target is in build range, or
    its current command is a positive non-build order (guard/repair/move).
  - Active construction is never interrupted; only genuine walking-to-site stalls or far-from-base
    commanders are stopped, blacklisted and recalled.
  - Added 25th mock scenario: long 20-second commander construction with visible nanoframe must
    complete without any `commander recalled` event.

- v0.1.35 code verification/bug pass:
  - Factory queue depth set to 2 on all factories (T2/air/naval previously queued 5-6 combat units,
    burying new constructor orders behind them); keeps active + next unit continuous.
  - Removed global T2 mex-upgrade priority before Support tasks; Support T2 constructors could never
    reach strategic fusion/anti-nuke/gantry. T2 Extractors still alternate mex/Moho and Support
    rotates Moho with strategic/support tasks.
  - Commander stuck margin tightened to buildDistance+20; fixed float loop counter, dead store and
    operator-precedence warnings.
  - Added 26th resource-share mock scenario (4 shares sent, 0 bad commands); verified with
    -Wall -Wextra -Wshadow -Wpedantic, clang-tidy (only padding notice), ASan/UBSan and 26 mock games.

- v0.1.36 long-build timeout/resume fix (gantry/fusion/nuke/LRPC):
  - Pending timeouts now scale with building cost: 2 min for cheap structures, 4 min for 300+,
    10 min for 1500+, 20 min for 5000+ metal projects; active construction is never dropped while
    the builder is at the work site.
  - Structure detection radius scales with footprint (up to 180 elmos), fixing large gantry-type
    buildings whose reported midPos is offset from the original build site.
  - Started sites are tracked after the nanoframe appears; idle builders can resume/assist
    unfinished expensive structures (up to 2-3 builders for T2 labs/gantry/fusion/nuke/LRPC),
    preventing abandoned gantries or builders wandering to the next building.
  - Assistance is only active after the opening basics are complete, so early constructor
    production is not diverted from nano/AA/radar/mex tasks.
  - Added 27th mock scenario: a long (>2 min) 12x12 gantry build whose reported position is
    offset 60 elmos, with the original builder removed mid-build and a second T2 builder
    resuming the same nanoframe; verifies 1 completed gantry, no duplicate structure, no
    build-task failure, and clean commands.

- v0.1.37 removed the commander stuck-walking/far-from-base recall implementation:
  - The v0.1.36 game log showed the Armada commander recalled at 10 s while walking to
    its first `armvp` lab (distance 239 elmos, moving only ~5 elmos/s under acceleration).
    The recall cancelled the lab order, blacklisted the site and sent the commander to
    build `armsolar` while the bot lab nanoframe was still unfinished.
  - Removed `runCommanderSafety`, its motion/recall state, `issueStop` and the recall
    blacklisting path entirely. The commander is no longer interrupted or sent home;
    low-ground build placement checks remain.
  - Added 28th mock scenario: 30-second commander lab build with no movement (old 8 s
    recall would trigger); verifies the single lab finishes with zero recall events.

- v0.1.38 constructor-swarm scaling (old opponent-log analysis):
  - Old opponent logs fielded 60-66 live constructors by minute 17, with 43-81 total
    constructor production decisions across land/air factories; KorgAI previously plateaued
    around ~20 workers due to low per-type caps (12 T1 land / 7 T2 land / 1-2 air / 1 rez).
  - Constructor targets now follow a global builder target curve:
    `2 + mIncome/7 + game_minutes`, capped at 72 builders, plus per-type caps
    (24 T1 land, 20 T2 land, 32 T1 air, 16 T2 air, 4 naval, 4 hover, 2 gantry)
    so every factory keeps producing cheap builders while below target.
  - Resurrect/reclaim bot target now scales from 1 to 5 with income.
  - Air mock scenario now asserts at least 10 T1 land and 10 T2 land constructors
    under high income (was only >=2), verifying the swarm scaling.

- v0.1.39 early-start alignment and Windows installer fix:
  - Fresh diagnostic log was found to be running **v0.1.26**, not the current build:
    it still had the old `armpw_wings` energy bug and old far-walking extractor
    failures. The Windows `install.ps1` had hardcoded `$Version = "0.1.24"` and
    did not remove stale KorgAI folders, so old builds could remain selected.
  - Windows installer now discovers the payload version from `KorgAI\<version>`,
    copies the shipped DLL/AIInfo, and removes other installed KorgAI versions;
    Linux installer does the same cleanup.
  - Opening build priority tuned to fresh opponent 0-6 min observations: first
    converter before defenses (~2.3-2.8 min), early air plant before base ring
    crowding (~2.8 min), second nano tower (~3 min), first advanced solar
    (~3.6 min), and early extractor target rising to 10 by minute 6.
  - Opening mock scenario now also asserts 2+ nano towers, 1+ advanced power,
    and 3+ early extractors.

- v0.1.40 early-economy recovery from the v0.1.39 real log:
  - Detected allied/other hidden extractor nanoframes from `getNeutralUnits`, so
    two KorgAI allies no longer race and fail on the same metal spot.
  - Failed extractor sites now retry after 30 s instead of 10 min (Moho upgrade
    20 s, other build failures 40 s), restoring expansion tempo after raids or
    temporary blocks.
  - Factories fill both queue slots with constructors while the total builder
    target is unmet (instead of alternating constructor/combat); builder target
    time ramp raised (`frame/1200`, cap 80) to catch opponent 14-16 workers by
    minute 6 and 30+ by minute 9.
  - Second factory (air plant) delayed until meaningful resources exist:
    4 power, 4 extractors, first converter, first nano, 2 static defenses and
    effective metal income >= 24, matching opponent ~2.8-3.8 min timing instead
    of overbuilding it at ~1.6 min with only 2 extractors.
  - Early power top-up priority moved before optional production; second nano
    and first advanced solar follow the air plant as in opponent build order.
  - Added 29th mock scenario: allied hidden neutral extractor nanoframe on a
    metal spot must prevent duplicate extractor orders.

- v0.1.41 base-centre build towers and more resource-focused workers:
  - Nano-tower placement now computes the centroid of base factories, energy,
    converters and extractors and scores candidate towers by how many key
    economy/factory buildings fall inside their build range (390+ elmos);
    clusters still cap at four mutually close towers. Towers no longer start
    only at the home corner.
  - Worker role pattern shifted toward economy work: 6 Extractor / 4 Power /
    4 Converter / 2 Support (was 5/3/3/5); every role still falls through to
    support/defence/tech when resource work is complete.
  - Air mock scenario now asserts nano coverage: at least one nano tower
    reaches a production factory and at least three reach energy/converter
    buildings.

- v0.1.42 construction resource cushion:
  - Added a metal budget gate for new buildings after opening: committed cost of
    unfinished own structures + pending build tasks may not exceed
    `55% of current metal + 10 seconds of metal income`; the very first project
    is always allowed so cheap/essential starts cannot deadlock.
  - Added an energy-pressure gate: buildings costing >200 energy are deferred
    when stored energy is below 8% (min 100) and income is not above usage.
  - Active-site helpers (`tryHelpUnfinished`, e.g. gantry resume/assist) bypass
    the gate so an existing project can always be finished.
  - Added 30th mock scenario: low bank/income with many idle constructors may
    start multiple expensive buildings sequentially, but never more than one
    expensive building at a time (`maxConcurrent=1`).

- v0.1.43 T2-progression / lag fix from the v0.1.42 4-AI server log:
  - Budget committed-cost no longer counts cheap exempt structures/pending
    tasks (<=110 metal). Previously an endless stream of cheap T1 buildings
    kept `committed > 0`, so expensive T2 labs/converters were starved and AI
    stayed on T1 forever; now T2 labs/converters/strategic projects can start.
  - Constructor swarm cap reduced 80 -> 48 with tighter type caps
    (T1 land 20, T2 land 12, air 18, adv air 10, naval/hover 2, gantry 1);
    log had teams with 36-100 builders and 150-223 power buildings.
  - Structure target caps reduced to keep server CPU sane: converters 60->32,
    nano 60->40, adv nano 16->12, radar 28->12, AA 30->14, static defense
    ~45->18, T1 factories 5->4, air factories 4->3, adv air 4->2.
  - Added army metal-value cap (`max(900, mIncome*18)`, x1.8 near enemy):
    T1/T2 factories stop spamming cheap units when cap reached; advanced
    factories/gantry get x2.5 cap so T2/T3 units still get produced.
  - Failure diagnostic logging and failed-site feature scans rate-limited
    (10 s / 4 s) to cut late-game server/log overhead.

- v0.1.44 Legion converter discovery fix from the same log:
  - Real log showed teams 3/8/9 (Legion) initialized with `conv=?(-1)` and
    `advConv=-1`, so they built zero metal converters all game while Armada
    team 2 built 60. Legion names (`legeconv`/`legadveconv`) contain "econv"
    rather than "makr/mmkr/fmkr" and callback metalMake is 0.
  - Converter discovery now also matches "econv"; added 31st mock scenario
    renaming the converter to `armaeconv` and asserting it is built.
  - Added per-tick performance diagnostics: every status interval logs
    `KorgAI: perf tick avgMs=... maxMs=... samples=...` to separate AI update
    cost from other engines/AIs/log I/O on the next real match.

- v0.1.45 terrain-safe basing, waypoint unsticking and 7-minute T2 plan:
  - Factories/large production buildings now require a flat open exit apron
    (no water, no cliff/hill slope within the keepout ring) before placement;
    fixes units piling against a hill/shoreline next to a bot lab.
  - Base rally is chosen on open land toward the enemy (fallback rings around
    home), threat detours are validated against water/slopes, produced units
    spread around the rally, and stationary combat units holding a stale
    order for 12 s get an open lateral recovery waypoint.
  - T2 lab gate moved from 6:00 to 4:30 with compact opening requirements
    (T1 lab, air plant, converter, adv solar, nano, 2 defenses+AA, 2+ army,
    income >= 26), given priority over routine role work and logged as
    `t2 plan: lab ordered/complete at ...s` so the next match can verify the
    target; added fast-t2 mock scenario with realistic build/production times
    asserting T2 completes before 7:00.
  - Pending metal extractors silently yield to allied/other-team extractors or
    any-faction hidden extractor nanoframes instead of logging failed-task
    diagnostics for races on the same spot.
  - Added 33rd terrain-factory/safe-rally mock scenario (hill + shoreline) and
    34th stuck-recovery scenario; all 34 mock scenarios pass.

- v0.1.46 Windows installer fix for custom BAR folders:
  - `Install.bat` now stays open so success/failure messages are readable.
  - `install.ps1` detects custom locations such as `C:\Games\Beyond-All-Reason`,
    accepts the BAR folder, data folder, engine folder or `AI\Skirmish` path, and
    prompts for the folder if auto-detection fails instead of exiting immediately.
  - README clarifies the required `AI\Skirmish\KorgAI\0.1.46\` folder layout for
    manual copies.

- v0.1.47 installer payload discovery fix:
  - Installer now recursively searches up to 4 folders deep, tolerates an extra
    extraction wrapper folder, works when run from inside an existing KorgAI
    directory, and prints the installer folder plus found files if payload is
    still missing. Uses `$PSScriptRoot` for a reliable script directory.
  - Added explicit README warning not to run `Install.bat` from inside the zip
    preview.

- v0.2.0 foundation/economy/placement pass (see `IMPLEMENTATION_PLAN.md`):
  - Added build speed, converter capacity and converter efficiency metadata from
    the public callback; startup logs converter economics.
  - Converter construction now follows actual energy surplus / converter
    capacity instead of fixed income-scaled counts; energy stalls self-correct.
  - Factory nano support floors: T1 lab 2, T2/air lab 4, gantry 9; nanos are
    placed in reach of each factory, and extra factories wait for nano support.
  - T2 constructors prioritise metal extractor upgrades, one hand per extractor.
  - Footprint-grid block placement replaces radial spreading for generators,
    converters, AA, defenses and the base radar; compact clusters stay near
    factory/economy anchors and preserve terrain/hill/water checks.
  - One base radar only; extra radars require uncovered outer coverage and pass
    a 0.45-radar-radius overlap check.
  - AA is demand-driven: cluster baseline, extra AA only when enemy air appears.
  - Failed build sites keyed by `(defId, cell)` so one failed def no longer
    blocks other buildings on that spot.
  - Added 37th factory-nano and 38th converter-surplus mock scenarios; tightened
    cluster-layout neighbor spacing assertion. All 38 scenarios pass.

- v0.2.1 scored builder election:
  - Replaced hard post-opening worker-role rotation with a compact utility
    election across expansion, energy, converters, nano support, defenses, AA,
    radar/jammer, advanced power, fusion, strategic buildings, mex upgrades and
    extractor claims.
  - Each job score combines target shortfall/urgency, role bias and walk
    distance from the builder; builders pick the best feasible local job.
  - Economy cluster anchor now uses the economy centroid, and advanced solar
    also snaps to the clustered lattice; compact layout improved (econ neighbor
    distance 158 -> 112 in the layout test).

- v0.2.2 production/army composition and squad behavior:
  - Weapon callback stats (DPS/AOE/range with cost fallback), unit combat
    worth and role portfolio targets from observed enemy composition and air.
  - Body/lag cost penalty for cheap spam; T1 lab switches to cheap fodder once
    T2 land lab stands; enemy army value feeds army target.
  - Builder workload scaling from active sites/open spots/income; helper travel
    limits and site worker caps; obsolete converter/energy reclaim.
  - Wave join window with committed unit set; formation ring target points;
    whole-squad retreat/regroup cooldown; focus-fire attack-unit commands;
    raid group separate; LRPC battery target focus; resurrection search around
    army field; lattice cluster cap/aisle/tiling counters.
  - Added 39th focus-fire and 40th obsolete-reclaim mock scenarios. All 40 pass.

- v0.10.3 second CPU audit:
  removed additional per-tick hot spots found across the whole decision tick:
  cached lowercase definition names and classification flags plus per-unit
  team/definition lookups; cached neutral units once per tick instead of
  radial engine queries per pending site; cached nano-tower guard targets;
  added an enemy spatial grid for strategic clusters, raid danger, air AA
  risk and builder safety; cached formation terrain checks and removed a
  duplicate open-ground probe; cached land-corridor BFS results with reusable
  generation-stamped buffers; cached enemy water state; reduced outer-threat
  scans to remote extractor/constructor assets; and removed a linear metal
  spot heat lookup. 135 mock scenarios still pass.

- v0.10.2 CPU guardrails:
  added runtime wall-clock protection so no single AI decision tick can keep
  consuming CPU indefinitely. A 12 ms soft target and 25 ms hard cap reduce
  builder batch size and placement-cell budgets automatically when the
  smoothed tick time rises above roughly 15 ms; placement scans stop at the
  hard cap, pending and spot scans can defer their remainder, later idle
  builders are deferred with fair rotation, and optional support stages are
  skipped on overloaded ticks.
  `perf:` now records `placeCap=`, `builderCap=` and `cpuGuard=`, and
  overloaded ticks log `cpu guard: ...`; added a slow-callback guardrail mock
  scenario; 135 mock scenarios pass.

- v0.10.1 CPU/playability fix:
  eliminated late-game per-second AI stalls on crowded bases. The placement
  scan now rebuilds the metal-spot claim map once per decision tick instead
  of re-scanning every unit for every candidate cell; failed building searches
  are cached briefly and all placement work is bounded by per-builder and
  per-tick candidate budgets; T2 lab, nano, defense and AA searches use
  bounded anchors/radii with a strategic retry cooldown; feature wreck scans
  cache scan lists and per-feature metadata; AA anchor deficits are computed
  once before sorting; idle builder batches rotate; `perf:` now logs
  `placeCells=` to verify bounded placement work; 134 mock scenarios pass.

- v0.10.0 BAR three-legged economy scaling and startup guide:
  startup opening now queues 2 mex -> generator -> 3rd mex + generator ->
  lab -> 2 construction turrets + energy storage -> base growth; T1 factory
  rhythm opens constructor -> two raiders -> resurrection bot -> second
  constructor (T1 resurrection bots available); one T1 land lab only, scaled
  with construction turrets instead of a second T1 factory; high-wind maps
  target ~10 wind turbines and low-wind maps anchor 3-4 solars, with energy
  and metal storage discovery/build; early T1 converters capped at two to
  avoid the wind-converter trap; T2 gate requires 6 minutes, stored or
  reclaimable metal >= ~1000, >=20 metal/s and >=300 energy/s; T1 lab,
  spare T1 solars and early converters become the T2 metal bank (never
  rebuilding the retired T1 lab); Commander/T1 constructors assist the T2
  constructor during Moho upgrades; standard fusion stepping stones scale
  to six; Advanced Fusion waits for heavy build power (20+ turrets / ~4000
  BP), two standard fusions and advanced-converter pairing; spare standard
  fusions are reclaimed after AFUS online; construction-turret targets follow
  the build-power rule (one per 100 E/s and 5 metal/s); stalled heavy projects
  pause land factory queues for up to two minutes before resuming; new
  mex-assist and batch-pause telemetry; 134 mock scenarios pass.

- v0.9.0 air, counter-mix and intel improvements:
  strike aircraft now choose static enemy economy and strategic targets from
  visible and remembered structures with route/target AA pricing, skip cheap
  mobile raiders and support bots, fall back to blind enemy-half metal spots,
  and hold at home when nothing is worth a sortie; factory army selection
  adds a per-metal square-law matchup value against seen enemy definitions
  (visible and remembered) alongside the role portfolio; a fast raider makes
  recon trips to unobserved enemy-half metal spots when enemy economy intel
  is missing; resurrection support bots scavenge front wreck fields when
  there is nothing to raise; new recon telemetry; 130 mock scenarios pass.

- v0.8.0 economy-harassment and army-control improvements:
  raiders now choose static enemy economy (extractors, converters, power,
  factories) from visible and remembered structures with danger pricing,
  ignore mobile support/resurrect bots, fall back to blind enemy-half metal
  spots when no enemy economy is known, keep a sticky goal, and operate even
  while the main army holds; a decaying enemy field-army peak holds
  outmassed pushes until enough power is gathered (with a bounded hold
  deadline and post-loss caution) while raids continue; losing squads fall
  back to the nearest rearward own tower instead of staging forward; nanite
  towers support actively producing factory queues; outer extractor towers
  use real weapon-reach coverage and scale with recent extractor losses;
  ground constructor production capped to leave factory time for the army;
  new massing/retreat/raid-blind telemetry; 126 mock scenarios pass.

- v0.7.1 build-power/tech recovery from the 1v1 loss log:
  direct core priorities are quota-limited and reserve a third of idle basic
  constructors for the market, while T2 constructors rotate advanced power,
  fusion, advanced nano and extractor upgrades instead of being consumed by
  unconditional upgrades; build-power towers are no longer starved behind
  endless extractor expansion; the T2 power switch requires an actual advanced
  power source, basic power can bridge deficits, and the energy-cost command
  guard only trips on a true deficit and never blocks power producers; local
  raids no longer stop constructor production or collapse factory queues;
  factory scaling unlocks gradually after T2 with nano coverage, nano/mex
  targets are rebalanced, early double air-plant drain without enemy air is
  removed, and builder escorts are capped; 123 mock scenarios pass.

- v0.7.0 radical economy/army/front rewrite:
  - Economy is continuous throughput: shortened bootstrap opening plan (19 early steps,
    released after 3 min at most), removed the global metal-commitment budget, added
    direct core priorities for power, extractor expansion, converters and build power,
    raised constructor targets/feed caps, factory queue depths (8-14), and constructor
    queue slots, and doubled builder slicing throughput.
  - Builders keep building through raids: local dodge uses actual enemy weapon reach,
    preserves non-started pending sites for adoption instead of deleting them, and
    factories no longer clear constructor queue heads under base attack.
  - Added public-callback map geometry: own/ally held-ground fields, allied structure
    and defence-cluster collection, and a sticky map front anchor preferring map centre,
    midpoint, chokepoints and frontmost allied defence positions (`front:` logs).
  - Main army stages and regroups at the forward front anchor (formation offsets keep
    ranged units behind melee) instead of home; attacks commit earlier with smaller
    waves, faster regrouping and no 40-second global freeze; lone raiders trigger only
    local defenders while real base groups trigger full recall; fight fallback ratio
    raised; focus fire removed the near-target skip.
  - Allied fortification: builders add towers/AA near observed allied defence clusters
    (capped by defence share, logged `ally fortify:`), and defence target scales with
    allied clusters.
  - Added `front:`, `status:` (income/mex/builders/sites/factories/army/attack/raid/core
    counters) and `ally fortify:` diagnostics; analyzer markers updated.
  - Added scenarios 121 lone-raid-local, 122 ally-fortify, 123 front-staging; updated
    legacy tests for shortened opening, queue retention, 5:00 T2 gate and new front
    staging; all 123 scenarios pass; warning-clean.


- v0.6.57 security and bounds review:
  - Hardened callback result handling: capped unit-def, build-option and resource-spot
    counts; guarded missing unit-cost and team callbacks; validated resource ids before
    resource-share queries.
  - Fixed all sort comparators that mixed distance/speed epsilons with tie-breakers
    (strict weak ordering violations); NaN-safe distance ordering; bounded spatial-grid
    query spans; clamped vision-map mip levels and grid dimensions; safe map-coordinate
    clamping on tiny/odd dimensions; added spot-loss index bounds check.
  - Fixed coastal defense fallback misclassifying ground towers as AA; fixed factory
    open-spot workload expression; pruned stale per-unit bookkeeping maps; avoided
    32-bit overflow in unit-id formation math; guarded all 120 scenarios pass.


- v0.6.40 real-log economy/expansion/air/anti-tower-spam pass:
  - New v0.6.39 All That Glitters log showed 4 mex until ~5 min, only 10 by ~6 min, metal banked
    full, 12+ towers by minute 7, factory queues repeatedly cleared under a single raider, no air
    plant against enemy bombers at ~10:10, and still zero Moho upgrades despite T2 completion.
  - Rewrote opening plan economy-first: extractors front-loaded up to 27 targets, compact wall of
    4 ground + 2 AA towers, early nanos/power/converters/advanced solar; T2 opening defense gate
    lowered from 7 to 4; base desired wall pre-T2 capped at 6 and scaled gently later.
  - Big maps (24+ metal spots or >=60M area) can add an early second T1 factory when mex count and
    metal fill support it, plus a third line after T2 with nano support and income. Removed the
    `nanoSupportReady` gate that prevented the first air plant when nanos were not clustered near
    the T2 lab; air plant/extra factories unlock before the opening plan finishes while base ground
    is safe (air-only threats do not block them).
  - Capped dedicated outer-extractor towers (1-6 by factory/income), skipped far-extractor anchors
    in coverage wall past the cap, and prevented emergency/opening tower spam from upgrading every
    tower to elite tiers. Added visible-ground-group lane emergency and compact defense formula.
  - Factory constructor blocking now uses ground-only threats and static-defense coverage:
    standing towers covering a raider no longer clear queues or stop factory constructor output;
    air-only threats no longer halt production. Static tower value capped per tower for coverage.
  - T2 constructor Moho upgrades run before routine opening construction, ignore the optional
    project budget cushion, skip the redundant footprint relief check on existing mexes, and log
    `mex upgrade: ...` (analyzer `mex_upgrade`). Stronger T1 fodder bias after T2.
  - Updated opening-sequence expectations and seeded AA in crew-join/field-reclaim setups; added
    112th big-map-opening, 113th air-plant-no-nano-cluster and 114th mex-upgrade-priority
    scenarios; all 114 pass; warning-clean.

- v0.6.41 real-log Comet Catcher Remake loss fixes:
  - Pending construction sites whose nanoframe has started (T2 lab, etc.) stay tracked when the
    assigned builder retreats, and nearby builders can adopt and finish the same hidden neutral
    nanoframe instead of ordering duplicate projects at new locations; T2 lab placement is bounded
    closer to home/nano support, and T2-complete checks no longer treat under-construction labs as
    finished. T2 power switching waits for a completed lab.
  - Factory queue emergency clearing is limited to a severe close multi-unit T1-lab push, never
    cancels defenders already queued behind the constructor, and uses a 20 s cooldown; small
    raiders no longer clear constructor heads or block constructor output when standing towers
    cover them (lower minimum static-cover value); genuine close pushes still prioritize combat.
  - Air plant / extra factory placement is no longer gated on `groundThreatNearBase`; air plant
    starts immediately after complete T2 when income allows, including while raiders are near.
  - Opening plan step completions are monotonic: losing an extractor mid-opening no longer rewinds
    the sequence into repeated M5/M6 rebuild loops; replacements resume through the normal market
    after opening. Versioned build/unit order logs now cap at 120 entries.
  - Full base recall now requires a real attack group (not a lone cheap perimeter scout); outer
    extractor raids are prioritized when the home threat is only a distant scout. Outer tower cap
    scales moderately (2-8 by factory count and income) while base wall reaches its compact
    floor first; base wall target no longer counts outer towers.
  - Added 115th air-plant-under-ground-threat, 116th T2-lab-constructor-Moho and 117th
    small-raid-no-queue-clear scenarios; strengthened 63rd queue-clear single-stop check; all
    117 pass; warning-clean.

- v0.6.42 reference-scaling strategy pass:
  - No fresh v0.6.41 game log was present; analysis used the latest available v0.6.40 log against
    the reference log. The reference AI scaled from 1 to 22 to 28 extractors, 9 to 138 to 572 metal/s and 1 to 28 to
    95 constructors over 16 minutes, while KorgAI plateaued near 11 extractors, 18-21 builders and
    30-50 metal/s before losing extractors.
  - Full-map expansion: extractor search radius 6000 -> 11000 elmos, opening mex target uncapped,
    extractor market priority raised, so distant spots on 80-spot maps are claimed instead of a
    home bubble.
  - Constructor swarm: builder target cap 64 -> 110, per-type caps raised (T1 48, T2 28, air 50,
    advanced air 18), builder/army ratio relaxed and builder demand scaled harder with income,
    open spots, factories and owned mex. Nano build-power target cap raised to 40 and advanced nano
    to 18.
  - Economy scaling: advanced solar cap 16 -> 24, T2 converter limit 12 -> 16, fusion start
    threshold lowered to 170/190 by wind, second T2 lab gate eased slightly, advanced power/nano
    scaling extended.
  - Builder survival and map response: retreat radius 750 -> 900, flee duration 3 s -> 4 s,
    dodge 340 -> 480-620 elmos blended toward home; local defenders also answer raiders attacking
    isolated far builders; Moho upgrade job priority raised (155 -> 230); outer extractor tower
    cap scales 2-8 with both held extractors and income milestones.
  - Strengthened scenario 112 to require 20+ extractors, a distant (>6200 elmos) extractor claim,
    2+ factories, 6+ builders and a compact 3-8 tower count; all 117 pass; warning-clean.

- v0.6.43 economy/scaling pass:
  - Builder market: role specialization raised (matching 1.55 vs non-matching 0.72), per-tick
    category congestion spreading, and incumbent-job persistence so builders keep a category instead
    of being retasked for a marginal competing job; market summary logs category picks.
  - Expansion: extractor spots now price expected arrival against the enemy's expected claim time
    (visible enemy constructors and enemy-base distance), enemy-half risk, and air-constructor
    remote-site bonus; recently lost extractor spots still reclaim first. Map-share pressure
    compares own extractors with visible/remembered enemy extractors and boosts extractor work when
    behind, logged as `map share:`.
  - Economy: free-energy EMA plus in-flight energy generation and pending converter capacity now
    determine converter targets; constructor demand adds a bank-spill term (unspent metal at full
    storage asks for more hands), and factory queues deepen with income (up to 10 slots) while
    same-tick factory orders are tracked by def and role so parallel lines do not over-order.
  - Updated scenario 117 (small raid) for resumed constructor work once towers cover the raid and
    added scenario 118 for map-share pressure plus market summary; analyzer reports `map_share` and
    `market`; all 118 scenarios pass; warning-clean.

- v0.6.44 army/defense/air/tech pass:
  - Remembered mobile enemy groups (last-seen position/power/role/air/eco over a decay
    window) plus expected enemy arrival-time queries; defense dispatch and outer/base
    tower anchors now weight arrival time, and full recall can trigger on a fast incoming
    group; logs include arrival in defense dispatch.
  - Fight ledger now calibrates `calibratedCombatScale` from actual health trades, applies
    it to fight estimates and local defense power, and tracks per-def combat exposure/loss
    used as a mild production quality factor; logs include scale/cal in fight lines.
  - Explicit squad state machine (`forming/moving/engaged/falling/regrouping`): mauled
    squads fall back together, committed squads keep their join window, and squad-state
    counts are logged.
  - Raid packs can form from surplus when the main army is not yet attacking, score
    remembered enemy defensive structures alongside visible guards, and log pack size;
    air wings hold strike aircraft until a minimum wing size is ready and log `air wing:`;
    air-plant worth also responds to unspent metal and remembered enemy air.
  - T2 gate now checks front-line pressure/home army ratio and logs `t2 value:`; second/
    extra T2 labs require actual extractor upgrades first; fusion start threshold discounts
    a large extractor-upgrade backlog.
  - Added scenario 119 for air-wing massing and extended scenario 118 for squad-state logs;
    analyzer reports `squad_state`, `air_wing`, `t2_value`; all 119 scenarios pass; warning-clean.

- v0.6.45 intel/late-game/diagnostics pass:
  - Remembered mobile enemy groups now contribute decaying threat on the grid after LOS loss,
    inform strategy profile/counter-mix/eco-heavy/air mass for a decay window, and provide
    remembered economy raid targets before falling back to remembered static structures; added
    `intel memory:` diagnostics with group/visible/air/arrival/tech/eco state.
  - Periodic `unit track:` diagnostics (tracked defs, calibrated scale, best/worst tracked unit
    factors), measured build-duration EMA (`build calib:`) used by builder ETA pricing, and
    analyzer markers for intel/unit/lrpc/build calibration.
  - LRPC placement evaluates high-ground candidate sites around the enemy-facing base side,
    logging `lrpc placement:` with elevation; gantry target derives its income carry threshold
    from its own cost instead of a flat 170-income gate.
  - Added scenario 120 for remembered enemy mobile-group intel; all 120 scenarios pass;
    warning-clean.

- v0.6.56 review fixes and cleanup:
  - Fixed squad local-assessment enemy power to use health-weighted combat power
    symmetrically instead of mixing cost-based and combat power; corrected enemy
    health scaling, squad/unit `avgHp` formatting, and air-factory fighter bias so
    fighters are produced to the desired count instead of always.
  - Fixed focus-fire secondary target selection to pick the nearest valid fallback
    target rather than the first one; fixed air-plant valuation log reporting the
    previous target count; fixed coastal-defense pending-kind accounting when a site
    is deduplicated.
  - Fixed enemy-economy diagnostics to avoid double-counting visible structures and
    mobile units, and to classify upgraded extractors relative to the T1 extractor
    rate instead of an absolute threshold; remembered enemy air now excludes
    currently visible aircraft.
  - Factory sent-order retirement now retires at most one order per factory/def per
    tick and drops orders for dead factories; expansion income query hoisted out of
    the spot loop; dead helper struct removed.
  - Removed personal environment paths and reference AI names from tracked docs;
    corrected stale documentation version/install paths.
  - All 120 scenarios pass; warning-clean.

- v0.6.55 performance caches and diagnostics cleanup:
  - Expansion spot claim status is cached once per tick across all builder calls;
    extractor terrain buildability and land-reach results are memoized per spot, with
    rebuild/memo counters exposed in the new `perf:` log alongside units, enemies,
    spots, idle builders, pending sites, remembered groups and sent orders.
  - Analyzer recognizes `perf`; scenario 118 extended; all 120 scenarios pass;
    warning-clean; ASan/UBSan run clean.

- v0.6.54 intel memory, scouting information value and health tracking:
  - Scout waypoint selection now ranks points by information value (time since
    last visited, proximity to remembered enemy structures, home distance) and logs
    `scout pick:`; remembered enemy economy structures feed the enemy-eco-heavy
    strategy profile after leaving vision.
  - `unit track:` now includes the average health fraction of live combat units, and
    the analyzer understands scout-pick markers.
  - All 120 scenarios pass; warning-clean.

- v0.6.53 air wing controller and plant valuation:
  - Air plant choice is priced from income, observed/remembered enemy air, seen enemy AA
    and existing air wing value, with rebuild priority when a wing exists without a plant;
    `air plant value:` logs valuation components.
  - Air-factory fighter production scales against enemy air plus wing size; strike
    targeting adds a route midpoint AA-risk sample; `air wing:` logs wing state
    (holding/striking/aborting) and fighter count vs desired.
  - Extended scenario 118; all 120 scenarios pass; warning-clean.

- v0.6.52 terrain-aware defense share and choke weighting:
  - Defense target now derives an asset-protection share from the metal value of
    buildings the wall covers and current danger, blended with the anti-spam count
    cap under pressure; `defense plan:` logs protected value, danger, share, share
    towers, desired towers and current towers/AA.
  - Defense anchor placement adds a terrain choke probe (buildable-cell count on a
    180-elmo ring) to lane and recent-attack-origin anchors so narrow approaches
    attract towers first.
  - Extended scenario 118; all 120 scenarios pass; warning-clean.

- v0.6.51 squad local assessment and focus-fire dosing:
  - Squad state machine now computes health-weighted squad combat power against enemy
    power within reach of the squad centroid, calibrated by the fight ledger; locally
    losing mauled squads fall back as a group and `squad assess:` logs own/enemy/weak/cal.
  - Ground focus fire applies a lethal-dose budget (enough squad DPS to kill the focus
    target in ~2.5 s); surplus shooters switch to a secondary target instead of
    overkilling, with `focusSkips` surfaced in squad-assess diagnostics.
  - Extended scenario 118; all 120 scenarios pass; warning-clean.

- v0.6.50 factory order ledger and derived constructor floor:
  - Added a persistent factory sent-order ledger (`FactorySentOrder`) that survives
    engine queue lag, retires when the unit appears near its line or ages out, and feeds
    constructor counting and role totals without double-counting visible queue commands.
  - Constructor floor now counts extractor-upgrade hands when a T2 builder exists;
    `factory floor:` logs target/workload/feed/spill/worker/open-spot/upgrade-hand terms.
  - `factory queue:` logs sent/retired/engine-queued counts, idle lines and army value vs
    target; scenario 118 extended; all 120 scenarios pass; warning-clean.

- v0.6.49 energy market and displaced upgrade stream:
  - Live energy price derives from converter ratio plus an energy-deficit premium; an
    `energy market:` log reports excess, pending generation/converter capacity, deficit,
    price, upgrade backlog and displaced-stream rate.
  - Expensive non-upgrade projects (fusion/advanced fusion) now pay a modest displaced
    extractor-upgrade-stream charge when T2 builders are available and upgrades are waiting;
    `t2 value:` logs derived readiness, displaced rate and energy price.
  - Extended scenario 118 for the energy-market log; all 120 scenarios pass; warning-clean.

- v0.6.48 site registry and expansion ledger:
  - All builder tasks are admitted through a central site registry adapter
    (`queueSite`) that collapses duplicate requests on the same def/position,
    adopts unowned requests, counts created/deduped/adopted/peeled/contested
    sites and logs `site: new ...` lifecycle summaries.
  - Extraction spot scoring adds sampled road-heat along the walk, parallel
    enemy-claim pressure from visible and remembered enemy constructors, and a
    low-income growth premium for safe fast spots; each chosen spot logs
    `expansion: pick ...` with score/threat/heat.
  - Contested extractor claims are counted separately; analyzer markers and
    scenario 118 extended for site and expansion-pick logs; all 120 pass.

- v0.6.47 cover fields, enemy economy and predicted intel:
  - Own coverage/influence field (`coverMap`) projects tower/radar protection on the threat
    grid; effective threat discounts builder job risk, and `fields:` logs home threat/cover.
  - Remembered enemy mobile groups now estimate velocity and extrapolate predicted position
    when computing defense/expansion arrival time; `enemy economy:` estimates visible/remembered
    enemy extractors, upgrades, converters, fusions and builders, and `strategy:` logs posture.
  - Air strike scoring adds target worth and expected loss abort checks (`air target:` includes
    `worth=`/`loss=`); squad state log adds average health fraction `avgHp=`.
  - Extended scenario 118 for fields/enemy-economy/strategy logs; analyzer markers updated;
    all 120 scenarios pass; warning-clean.

- v0.6.46 priced jobs and expansion ledger:
  - Builder pricing now computes a shared job price (metal, energy opportunity at converter
    rate, build time stretched by metal feed, wage-priced walk/build time, lock-up/late-start
    horizon discount, and trip risk) in `price context:` diagnostics; ETA priority uses the
    priced value instead of flat payback.
  - Expansion ledger tracks per-spot heat, recent loss frames, and failed build penalties;
    hot spots are priced rather than blindly retried, with periodic `expansion ledger:` logs.
  - Site helper crew caps now derive from remaining build time and progress; adoption/peeling
    counters added; analyzer markers `price_context`, `expansion_ledger`.
  - Extended scenario 118 for context/ledger logs; all 120 scenarios pass; warning-clean.

- v0.6.39 base-defence, fighting groups and outer-extractor towers:
  - Full base defence now triggers for any attack within 1800 elmos of home and explicitly orders
    every combat unit (including guard/escort/scout/air units) onto the defence, split into squad
    flank slots around the threat; army-role logs show all units as main during full defence.
  - Added persistent fighting groups (target size 4, max 6 squads) with clustered rally points and
    flank approach anchors around the attack target; main squad keeps focus fire while flank squads
    approach separate anchors and then join focus fire.
  - Added dedicated outer-extractor tower placement for uncovered far extractors, scheduled even
    when base tower count meets its normal target; outer towers use the cheap standard tower and
    skip while the home core itself is under direct attack.
  - Updated the 35th cluster-layout scenario to accept dedicated outer-extractor towers; added
    109th base-full-defence, 110th attack-fighting-groups and 111th outer-tower-saturated-base
    scenarios; all 111 pass; warning-clean.

- v0.6.38 real-log fixes: T2 constructor recognition and builder retreat cleanup:
  - Added advanced extractor, advanced fusion, shield, anti-nuke, nuke and LRPC build options to
    `isRealConstructorDef` so T2 constructors such as Cortex `corack` are recognized and produced.
  - Removed the `openingDone` gate on T2 extractor upgrades so T2 constructors can upgrade Mohos as
    soon as the T2 lab stands.
  - Builder retreat now does a short 340-elmo local dodge unless a safe factory/home is already
    within 900/1200 elmos, and clears any in-flight pending site instead of allowing a 40 s timeout
    and blacklist.
  - Added 107th T2-constructor-detection and 108th builder-retreat-task scenarios; all 108 pass;
    warning-clean.

- v0.6.37 defer obsolete reclaim until five fusion reactors:
  - `tryReclaimObsolete` now returns early until five fusion reactors stand, preventing premature
    solar/basic-converter reclaim and rebuilding loops during the T2 transition.
  - Logs `obsolete reclaim: ... fusion=...`; analyzer reports `obsolete_reclaim`.
  - Updated 40th obsolete-reclaim scenario to include five fusion reactors; added 106th
    reclaim-gate scenario confirming no reclaim with four fusions; all 106 pass; warning-clean.

- v0.6.36 independent air wing budget:
  - Air plants target a separate wing-value cap based on income and enemy air power; land army
    saturation no longer blocks fighter/bomber production. Logs `air build: ...`; analyzer reports
    `air_build`; added 105th air-wing-cap scenario; all 105 pass; warning-clean.

- v0.6.35 independent naval fleet budget:
  - Naval/hover factories target a separate fleet value cap based on income and enemy naval
    power; land army saturation no longer blocks ship production. Logs `naval build: ...`;
    analyzer reports `naval_build`; added 104th naval-fleet-cap scenario; all 104 pass;
    warning-clean.

- v0.6.34 scaled anti-nuke reserve:
  - Anti-nuke stockpile target scales from 8 to 20 with visible enemy nuke silos instead of a
    fixed 10; logs `antinuke reserve: ...`; analyzer reports `antinuke_reserve`; added 103rd
    antinuke-stockpile scenario; all 103 pass; warning-clean.

- v0.6.33 remembered-target safety pricing:
  - `bestRememberedEnemyStructure` adds a threat-memory penalty (up to 1400) and a shield-generator
    bonus (-300), avoiding defended remembered targets when a safer one exists.
  - Added 102nd memory-safety scenario; all 102 pass; warning-clean.

- v0.6.32 strategic ground focus:
  - Focus scoring adds -800 priority for non-economy enemy shield generators, nuke silos and
    anti-nuke installations.
  - Added 101st ground-focus-strategic scenario; all 101 pass; warning-clean.

- v0.6.31 energy-stalled production weighting:
  - Detects power stalls (`energyIncome + 2 < usage` or energy below 10% storage) in factories.
  - Includes `costEnergy * 1.5` in effective unit cost while stalled so low-energy units are
    preferred in the role portfolio.
  - Added 100th energy-stall-production scenario; all 100 pass; warning-clean.

- v0.6.30 T1 fodder bias after T2:
  - T1 land labs bias portfolio selection toward cheap units and raider/riot roles once a T2 land
    lab exists, while discounting heavy/artillery/skirmish picks.
  - Added 99th t1-fodder-bias scenario; all 99 pass; warning-clean.

- v0.6.29 air plant hold retreat:
  - Added nearest-air-plant helper shared by damaged aircraft retreat and air-strike hold return.
  - Added 98th air-hold-retreat scenario; all 98 pass; warning-clean.

- v0.6.28 multi-factory queued-role balancing:
  - Role portfolio `roleHave` includes queued combat units read from factory command queues.
  - Added 97th queued-role-balance scenario; all 97 pass; warning-clean.

- v0.6.27 value-aware resurrection priority:
  - Resurrection scoring subtracts unit value (cost*1.5 capped, heavy/artillery bonus) from
    travel distance and tracks the resurrected def; logs `resurrect priority: ...`; analyzer
    reports `resurrect_priority`; added 96th resurrect-priority scenario; all 96 pass; warning-clean.

- v0.6.26 forward field reclaim:
  - Reclaim scanning covers both the home area and a far builder's local field; idle far
    constructors near valuable reclaimable features clear them before optional market jobs.
  - Logs `field reclaim: ...`; analyzer reports `field_reclaim`; added 95th field-reclaim
    scenario; all 95 pass; warning-clean.

- v0.6.25 nano tower repair fallback:
  - Nano towers with no unfinished construction in range scan damaged nearby assets, scoring by
    missing health and critical structure value, and issue repair orders before falling back to
    guarding a factory.
  - Logs `nano repair: ...`; analyzer reports `nano_repair`; added 94th nano-repair scenario; all
    94 pass; warning-clean.

- v0.6.24 mass enemy air tech urgency:
  - Seeing 4+ enemy aircraft sets enemy-tech pressure, enabling the 3:00 T2 emergency gate alongside
    visible heavy enemy tech.
  - Added 93rd air-tech-urgency scenario; all 93 pass; warning-clean.

- v0.6.23 fighter intercept prioritization:
  - Enemy bombers and nukes receive strong intercept priority, heavy/assault aircraft moderate
    priority, and scouts are deprioritized relative to closer threat distance.
  - Added 92nd air-intercept-priority scenario; all 92 pass; warning-clean.

- v0.6.22 strategic deferral under ground threat:
  - Ground enemy presence within 2200 elmos of home defers gantry, fusion/advanced-fusion, LRPC
    and nuke jobs while leaving anti-nuke/shield/defence available.
  - Logs `strategic defer: ...`; analyzer reports `strategic_defer`; added 91st strategic-defer
    scenario; all 91 pass; warning-clean.

- v0.6.21 critical repair priority:
  - Repair scoring weighs missing health, combat units, low-energy energy buildings, and critical
    structures (shield/anti-nuke/nuke/LRPC/fusion/gantry/factories/air/naval).
  - Badly damaged critical buildings preempt optional builder-market jobs so repair happens before
    new projects; logs `repair priority: ...`; analyzer reports `repair_priority`; added 90th
    repair-priority scenario; all 90 pass; warning-clean.

- v0.6.20 LRPC strategic target priority:
  - LRPC cluster scoring adds 1.6x for nuke/anti-nuke, 1.5x for shield generators, and 1.4x
    strategic-neighbor weight for nearby nukes/anti-nukes.
  - Logs `lrpc target: ...`; analyzer reports `lrpc_target`; added 89th lrpc-target scenario; all 89
    pass; warning-clean.

- v0.6.19 coastal defence and AA:
  - Coastal defence placement now prioritizes an AA tower near the water point when enemy air is
    active and no coastal AA exists, with light/heavy/elite AA tier selection by tech/income/air.
  - Coastal ground towers escalate to heavy or elite tiers under T2 tech/danger/income.
  - Coastal job scores gain an enemy-air priority bonus; logs `coastal defense: ...` and analyzer
    reports `coastal_defense`; added 88th coastal-defense scenario; all 88 pass; warning-clean.

- v0.6.18 air strike target independence and strategic air priority:
  - Air strike target scoring adds bonuses for enemy anti-nukes and shield generators.
  - Air units issue attack-unit orders against the dedicated air target rather than falling back
    to the generic ground focus, while ground units keep generic focus behavior.
  - Logs `air target: ...`; analyzer reports `air_target`; added 87th air-target scenario; all 87
    pass; warning-clean.

- v0.6.17 raid target safety pricing:
  - Raider economy target scoring adds danger from enemy combat and static defence within 900
    elmos (static weapons weighted higher) before choosing the cheapest target.
  - Logs `raid target: chose ... danger=... score=...`; analyzer reports `raid_choice`; added
    86th raid-safety scenario; all 86 pass; warning-clean.

- v0.6.16 critical ally resource sharing:
  - Share logic distinguishes overflow (>72% storage) from emergency donor mode (>=50% storage)
    and targets critically starved allies (<15% storage, at least 45% reserve kept) with a
    15% storage cap.
  - Logs `resource share: ... critical/overflow`; analyzer reports `resource_share`; added 85th
    resource-share-critical scenario; all 85 pass; warning-clean.

- v0.6.15 air plant retreat:
  - Damaged aircraft target the nearest own T1/T2 air plant as a repair/retreat point, falling
    back to home when no plant stands.
  - Logs `air retreat: ...`; analyzer reports `air_retreat`; added 84th air-retreat scenario;
    all 84 pass; warning-clean.

- v0.6.14 nuke saturation targeting:
  - Ready-nuke count is compared with the covering anti-nuke count per target cluster; enough
    missiles remove the coverage discount (small bonus) while insufficient missiles keep the
    uncovered-value preference.
  - Added 83rd nuke-saturation scenario; all 83 pass; warning-clean.

- v0.6.13 anti-nuke coverage placement:
  - Anti-nuke placement scores factory/economy/home/high-value anchors by uncovered protected
    building value inside the intercept radius (discovered weapon range or 700 fallback).
  - Extra anti-nuke systems spread to uncovered clusters instead of stacking at home.
  - Logs `antinuke placement: ...`; analyzer reports `antinuke_placement`; added 82nd
    antinuke-coverage scenario; all 82 pass; warning-clean.

- v0.6.12 range-aware stand-off:
  - Artillery/skirmish units target a stand-off destination derived from actual discovered weapon
    range (72% range, clamped 180–620) with a small lateral spread on the approach side, keeping
    them behind the melee ring.
  - Added 81st artillery-standoff scenario; all 81 pass; warning-clean.

- v0.6.11 naval group control:
  - Water-only combat units now get a dedicated naval target: nearest visible enemy ship/water
    target within 6500, or a patrol rally offset toward water from the shipyard.
  - Naval units skip land rally/water-corridor logic, retreat to the water rally when damaged, and
    log `naval group: ships=... target=enemy/patrol ... water=(...)`.
  - Analyzer reports `naval_group`; added 80th naval-group scenario; all 80 pass; warning-clean.

- v0.6.10 allied defense support:
  - Collects allied static structures alongside ally extractor spots.
  - When own base is quiet and the main wave is gathering/not attacking, dispatches up to 4
    nearest combat units to a visible enemy attacking an ally structure within 4200 elmos of home.
  - Excludes ally support units from main wave/attack selection and logs `ally defense:`.
  - Analyzer reports `ally_defense`; added 79th ally-defense scenario; all 79 pass; warning-clean.

- v0.6.9 defence tiers and AA value pricing:
  - Added detection for elite T2/T3 static ground towers and elite heavy-AA towers above the
    existing light/heavy tiers.
  - Ground/AA tower selection escalates to elite tiers under T2 tech, income, existing tower
    counts or heavy enemy air, including forward defence-lane anchors; logs `defense tier: elite`.
  - AA anchor demand scales with protected building value and local threat instead of fixed
    cluster counts.
  - Fixed elite AA towers being counted as generic defence rather than AA, which could overbuild.
  - Analyzer reports `defense_tier`; added 78th defense-tiers scenario; all 78 pass; warning-clean.

- v0.6.8 shield network:
  - Shield generator callbacks are mocked in the harness and T2 builders can build the shield.
  - `tryShield` scores factory/economy/home/threat-approach anchor candidates by uncovered
    important-building value within the discovered shield radius; already-covered buildings do
    not attract extra shields.
  - Logs throttled `shield placement: anchor=(...) score=... radius=... shields=...`.
  - Analyzer reports `shield_placement`.
  - Added 77th shield-network scenario; all 77 pass; warning-clean.

- v0.6.7 measurement cleanup:
  - Split lifetime command counters in `metrics` (structure vs factory orders, reclaim, repair,
    guard, move, stop, stockpile, launch, fight, losses, peak units/combat/builders/enemies/air,
    lifetime avg/max tick ms) while keeping the legacy `summary` line.
  - Perf slices now time collection/update too, log per-tick averages with sample count and
    mode/total, and status/perf logging waits for the first decision tick so the spend profile is
    populated.
  - Fixed `analyze_log.py` status parsing (it had drifted from the full status field schema),
    added metrics/perf tick/perf slice parsing, advFusion/shield peaks and JSON perf output.
  - Added 76th metrics-cleanup scenario; all 76 pass; warning-clean.

- v0.6.6 defence, air and strategic depth:
  - Defence approach lane: forward + two shoulder anchors toward the weighted visible enemy
    approach / recent attack origins, heavy defence tier on forward lane anchors, throttled
    `defense lane: anchor=(...) dir=(...) weight=... standoff=...` log.
  - Air intercept: AA-capable air units attack visible enemy aircraft near own airspace even while
    a ground strike is held, logging `air intercept: <unit> -> enemy air#<id>`.
  - Strategic nuke targeting discounts clusters covered within 950 elmos of enemy anti-nuke
    installations (factor 1+4*cover, anti-nuke itself slightly preferred), logs
    `strategic target: nuke (x,z) antiNear=... score=... ready=...`.
  - Analyzer reports defense-lane, air-intercept and strategic-target events.
  - Added 73rd defense-lane, 74th strategic-target and 75th air-intercept scenarios; all 75 pass;
    warning-clean.

- v0.6.5 spend split and production targets:
  - Extended `SpendProfile` with metal/energy fill, active-site load and threat-ratio inputs plus
    `builderNeed`/`armyNeed` factory demand multipliers.
  - Full metal banks raise build power/army/builder targets; low energy fill raises economy and
    builder demand; high energy fill with surplus trims economy; strong visible home threat raises
    defence/army demand and suppresses builder demand.
  - Constructor portfolio caps computed from the global builder target (65% T1 land, 35% T2 land,
    55% air, 20% advanced air, with floors/caps) instead of fixed constants.
  - Factory builder target and army value target scale with the spend profile; urgent army gap
    stops post-scripted factories from leading an empty queue with a constructor.
  - Periodic `production targets:` log and analyzer count.
  - Added 71st spend-bank and 72nd spend-threat scenarios; all 72 pass; warning-clean.

- v0.6.4 combat calibration, squad ownership and target priority:
  - Fight ledger samples own and LOS enemy combat health while forces are in contact; after
    disengage it compares health exchange and nudges the attack-retreat ratio (bounded 1.20–1.75),
    logging `fight ledger: ownHealthLost=... enemyHealthLost=... ratio=... threshold=...`.
  - Explicit per-tick squad role ownership for every combat unit (main/local/guard/scout/raid/
    escort/hold) logged as `army roles: ...`; builder escorts excluded from scout/raid/staging.
  - Focus targeting adds armed-danger weighting (`Military::combatPower`), role bonuses for
    artillery/heavy/AA, unarmed penalty, and damage/finishability bonuses; AA focus check uses
    discovered `aaDps` as well as role.
  - Analyzer reports fight-ledger and army-role events.
  - Added 68th fight-ledger, 69th target-priority and 70th role-ownership scenarios; all 70 pass;
    warning-clean.

- v0.6.3 builder economy, crews and escorts:
  - Replaced hardcoded energy/converter/extractor gain guesses with discovered building stats and
    real nearest-spot travel time; `etaPriority` maps payback (metal + energy-equivalent cost,
    build and walk time vs gain) to a bounded job multiplier used for energy, converter, advanced
    power, fusion, advanced fusion and extractor jobs.
  - Crew joining extended to all unfinished sites above 80 metal: max workers derive from cost and
    build time (1–4), helper joins only when travel leaves meaningful remaining work, and logs
    `crew join: <builder> -> <site> workers=n/max`.
  - Builder escorts: far constructors with a nearby non-economy enemy get one nearby uncommitted
    combat unit guarding them (prefers AA-capable vs air, raider/assault vs ground), excluded from
    main wave/local responders; escorts stop/release when builder returns within 900 of home or
    threat clears. Logs `escort assigned: ...`.
  - Analyzer reports crew-join and escort-assigned counts.
  - Added 66th crew-join and 67th builder-escort scenarios; all 67 pass; warning-clean.

- v0.6.2 intel / vision / contact memory:
  - Uses the public `Map_getLosMap` / `Map_getRadarMap` callbacks (cached every 2 s, mip-aware,
    fallback to flat contacts when absent or dimension-mismatched) to mark enemies as LOS-seen vs
    radar-only.
  - Focus fire, air strike targets and LRPC/nuke target selection skip radar-only contacts; radar
    contacts still count in threat/defence power and composition memory at half weight.
  - Remembered enemy building list (3-minute window, up to 96 entries): scouting and raiding use
    remembered extractors/factories/power when no visible economy target exists; reduced
    composition memory keeps counter-mix after contact loss.
  - Attack-origin memory from enemy sightings near own structures and destroyed-building positions
    adds up to 180-weight bonus to defence anchor pricing and extra refill anchors.
  - `tools/analyze_log.py` now reports build/unit order prefixes, T2 timings, last enemy memory
    and counts for opening preemption, defence dispatch, air holds/aborts, builder retreats,
    factory queue clears, structure losses, fight estimates, remembered scout/raid targets.
  - Added 64th radar-contact and 65th contact-memory scenarios; all 65 pass; warning-clean and
    ASan/UBSan clean.

- v0.6.1 army response, air safety and builder survival:
  - Proportional defence dispatch: local enemy power vs nearby own army/static defence; small
    raids get the home guard plus a bounded set of nearby responders while the main wave keeps
    attacking; only a threat that outweighs local defenders or reaches the core triggers full
    recall/regroup. Logs `defense dispatch: local/full` and responder power.
  - Air strike risk control: compare target AA risk (reduced by fighter cover) against a wing-size
    budget; hold aircraft at home when too risky (`air strike held`), abort 30 s on aircraft loss
    and return survivors home (`air strike aborted`).
  - Constructor-only retreat from nearby enemy ground units (commander excluded); under base
    attack clear a constructor head order from land-lab queues with `COMMAND_UNIT_STOP`, shrink
    queue depth, and keep local-defence thresholds tighter.
  - Added 60th air-hold, 61st builder-retreat, 62nd proportional-defence and 63rd queue-clear
    scenarios; all 63 pass; warning-clean and ASan/UBSan clean.

- v0.6.0 combat/intel/defence pass before the next real test:
  - Opening emergency preemption: when enemies are near base, aircraft are overhead or a
    building was just destroyed, builders switch to repair/AA/tower cover before resuming the
    opening plan; the 30 s unreachable-step timer pauses under emergency. Logged `opening preempted`.
  - Enemy role composition memory with ~20–30 s half-life, tracking combat roles only; periodic
    `enemy memory:` log. Production uses it for counter-mix/role targets.
  - Production scripted rhythms now apply only to the opening (T1 first 39 orders, T2 18, air 8);
    afterwards factories use adaptive constructor/combat pricing (army gap, role portfolio,
    remembered enemy composition, unit stats).
  - Matchup-aware fight estimate in `runArmy` using discovered health/DPS/range/AOE/AA stats,
    static-defence bonus, health discount and separate ground/anti-air pools, with
    `fight estimate: ... -> fall back` logs; air target scoring weights enemy AA by real AA DPS.
  - Lost-building memory: destroyed structures add a threat pulse; defence/AA coverage anchors
    prefer recent holes, recently destroyed extractor spots are reclaimed first, and intentional
    reclaim is excluded. Fixed factory placement to keep its apron clear of unclaimed metal spots.
  - Fixed advanced-nano demand accounting so it upgrades existing nano coverage instead of
    overbuilding basic towers during T2.
  - Added 57th opening-preempt, 58th lost-structure-refill and 59th enemy-memory scenarios.
    All 59 pass; warning-clean and ASan/UBSan clean.

- v0.5.0 mirrored opening/build sequence from the fresh 1v1 loss log:
  - Diagnosis from the log: auto factory choice built a vehicle plant while the opponent opened a
    bot lab; KorgAI's constructor count stayed at 3-6 (opponent 19-25-31-80 across the game),
    mex count stalled around 6-7 (opponent 20 -> 51 -> 76), and it built 0 advanced solars, 0
    air plants and no advanced economy before losing its base/economy around minute 13.
  - `factorytype=auto` now defaults to bot labs (auto/bots/vehicles still supported; vehicles can
    be forced).
  - Added a logged 71-step opening plan matching the opponent's build order: bot lab, extractor/
    solar interleave, light tower, converter, two more towers, solar/tower/solar, advanced solar,
    radar, then interleaved extractors, light towers (9), converters (9), advanced solars (11),
    nano towers (12) and 20 extractors by the T2 transition. Unreachable/blocked steps skip after
    30 s, converter steps respect actual energy surplus, and a 9-minute valve releases the market.
  - T2 timing: normal first T2 lab ordered at the 6:30 gate (390 s) once 4 nanos, 3 converters,
    2 advanced solars, 7 defenses and extractors exist, finishing near 8:30; enemy heavy tech
    keeps the 3:00 emergency gate. T2 site receives builder/nano assistance while pending.
  - Production rhythm: T1 bot labs follow a 39-slot role order (raider, constructor, riot, then
    alternating constructors and combat), T2 bot labs mix constructor/artillery/AA/heavy/assault,
    and air plants open bomber -> constructors -> fighters/raiders. Land/air queues hold 4/6
    orders, T1 labs no longer stop making constructors/real units after T2, and constructor
    targets/army ratio were raised to match the opponent's builder ramp (target up to 64 builders).
  - Economy scaling: 12 basic nano towers before T2 and 24 late, 9 converters before T2 gated by
    energy surplus, 8 basic + 11 advanced solars in the opening, later fusion/advanced-air gates,
    early mex target raised to 64, builder slicing 12 -> 24 per tick; obsolete basic power/
    converters can be reclaimed once replacements exist even during the opening.
  - Tests: updated timings/durations for the 6:30 T2 gate, auto-bot default and early AA deferral;
    added 56th opening-sequence scenario asserting the exact first 15 structure orders and first
    10 factory orders. All 56 pass; warning-clean and ASan/UBSan clean.

- v0.4.0 own architecture pass (ideas studied from the reference AI, original implementation):
  - New `korgai_market.h`: trip-risk utility for builder job scoring and a
    protection-gap value for allocating wall slots by uncovered ground value
    and local threat instead of stacking fixed rings.
  - Counter-mix production: `Production::counterMixBonus()` weights candidate
    roles against the observed enemy role composition (raider into artillery,
    artillery/heavy into masses, AA into air, etc.) on top of role portfolio
    gaps; factories now answer actual enemy composition shares.
  - Home guard: while the main army pushes, a small reserve (1-4 units scaling
    with surplus army and aggression) guards the nearest factory/commander;
    guards are released and everyone defends together when enemies come near.
  - Coverage-driven ground defense: after the initial factory/economy cluster
    towers, next wall slots go to the highest-value uncovered base anchor or
    outer extractor within weapon reach instead of pushing isolated towers far
    toward the enemy base.
  - Builder work slicing: at most 12 idle builders are evaluated per 1-second
    decision tick with a rotating cursor, spreading large constructor swarms
    across ticks to cut single-frame CPU spikes; jobs also take a threat/travel
    trip-risk discount.
  - Added 54th home-guard and 55th defense-coverage scenarios; all 55 pass.

- v0.3.4 1v1 army/defence production fix:
  - Diagnosed the v0.3.3 1v1 log: every factory queue slot went to constructors
    (7 constructors at 4.5m, 18 at 7.6m, still 16 at 12m) while combat stayed at
    0-1 units; when the enemy arrived there was nothing to defend except static
    towers.
  - Constructor production is now gated by a garrison floor (grows with land
    labs and enemy presence), an army-ratio cap (`2 + combat/2` constructors),
    and one constructor queue slot per factory so a single factory alternates
    builder + combat instead of burying combat behind two builders.
  - The T1 land lab yields to army/fodder production once a T2 land lab stands
    (except emergency when constructors were wiped out).
  - Under a nearby enemy, local home combat value is compared with the enemy
    combat value near base; factories pause constructors and produce combat
    defenders until the local threat is covered, with an extra home-defence
    army value allowance and a wider base-defend radius (3000 normal).
  - Resurrect-bot production also waits for local defence coverage; army
    counters exclude new constructor priority changes from stalling garrisons.
  - Added 52nd army-not-starved scenario (high income single lab produces 25
    combat vs 11 constructors) and 53rd under-attack production scenario (0
    constructor orders, 23 combat orders while enemies sit on the base).

- v0.3.3 footprint-pitch blocks, shared streets and power bands:
  - Economy/energy/converter/advanced-solar/nano blocks now pack on their own
    footprint pitch (no extra +12/+18 gaps); buildCellFree also rejects
    axis-aligned footprint overlaps against standing/pending structures so
    tighter packing cannot collide with larger mixed-size neighbours.
  - Base streets are phased from the map corner (centers at 360 + 720k on both
    axes) so allied bases share the same street lines; cardinal base axis snap
    keeps new clusters and bands flush with the world/street grid.
  - Heavy power band: fusion and advanced fusion prefer a rear band behind the
    nearest factory (away from the cardinal enemy direction), with economy/
    home fallbacks if the rear is off-map or unbuildable.
  - Nano blocks use tight footprint lattices near factories; advanced fusion
    included in nano coverage anchors; 50th compact-economy and 51st
    heavy-power-band scenarios; 49th street test updated for shared phase.

- v0.3.2 limited-space power/placement pass:
  - Power tier switch: once a T2 lab stands and any T2 power source exists, new
    T1 wind/solar and basic converters stop being added; advanced solar, fusion,
    advanced converter and (when a constructor can build it and income allows)
    advanced fusion take over. Existing excess T1 generators/basic converters
    are reclaimed once T2 power has real headroom, freeing land.
  - Late power phase: after advanced fusion is buildable/affordable, normal
    fusion and advanced solar growth stops (small replacement reserves only);
    advanced fusion is the only new generator added.
  - Base street grid: crossing walkways on both axes every 720 elmos, phased so
    home sits mid-block, kept clear of non-extractor building footprints in the
    base/approach region. Lane width is derived from the widest ground hull we
    own or can produce (min 64 elmos), replacing the old turret-derived aisle.
  - Lattice/cluster aisles now use that same fielded-hull width; economy anchor
    includes advanced fusion; logging adds base street width, advFusion def/count
    and pending advanced fusion.
  - Added 47th power-switch, 48th advanced-fusion and 49th street-grid mock
    scenarios; all 49 pass.

- v0.3.1 8v8 mixed-lobby log pass:
  - Diagnosed the v0.3.0 log: T2 was healthy (lab complete 4:23) and income peaked at 273/s,
    but the army metal-value cap (~7k) left factories idle while the bank filled; the base was
    then wiped by an air/assault wave with only 9 AA and 10 turrets, and its 0.3.0 gantry/LRPC/
    nuke stayed at 0 because first strategic projects were rejected by the construction cushion.
  - Army target now scales from income (42x/s), enemy combat value, danger and bank storage
    pressure, with advanced factories queued before T1 fodder and live-combat count limits.
  - Turret cover scales with mex/production spread (cap 24); AA scales with production spread
    and enemy air (cap 28) and is placed around factory/economy/outer-extractor anchors instead
    of stacking on one approach; shields scale up to 3.
  - First fusion (two), gantry, LRPC, nuke silo, anti-nuke and shield ignore the construction
    cushion; gantry placement scans 4200 elmos with relaxed clearance; failed strategic
    placement retries are throttled so all idle builders do not repeat the search every tick.
  - Slope-aware land reachability rejects cliff/steep steps (no more 2–5 km doomed mex walks);
    failed build sites are updated and blacklisted longer; new mex/upgrade tasks skip allied
    neutral extractor nanoframes; scavenger assist drone no longer selected as resurrector.
  - Startup defnames now print advFactory/gantry/fusion/air/advAir/advNano/shield; status adds
    shield and pending gantry/LRPC/nuke/antinuke/shield/fusion/mex2 counts.
  - Added 43rd army-storage, 44th AA-spread, 45th strategic-budget and 46th cliff-mex mock
    scenarios; all 46 pass.

- v0.3.0 completes the staged plan:
  - Modularized the source into subsystem headers (catalog, placement lattice,
    economy, production roles, defense coverage, military formation, spatial
    grid, planner/ETA, performance/logging) included by the core implementation.
  - Spatial bucket grid for owned-unit queries in placement/coverage/structure
    checks; precomputed def metadata and cached sub-slice timing.
  - Spend profile from income/energy/danger/air context; ETA/payback factor for
    economy jobs; enemy-tech urgency advances T2 gate to 3:00; counter profiles
    for enemy economy-heavy/turtle/tech armies.
  - Defense/radar coverage now weighted by protected building value and local
    threat; coastal defense near naval water point; shield generator discovery
    and demand-driven build under artillery/danger; LRPC battery focus.
  - Terrain corridor BFS waypoint routing around water plus enemy-facing base
    axis for new lattice cluster seeding.
  - Per-subsystem timings and decision counters logged every status interval.
  - Added 41st radar-coverage/AA-discipline and 42nd enemy-tech T2-urgency
    mock scenarios; all 42 pass.

- v0.1.48 T2-starvation and clustered-base overhaul from the Cortex log:
  - Fixed first T2 lab never being placed because the resource cushion treated
    its 2200-2600 metal cost as unaffordable while converters/power/factories
    were pending. First T2 lab now bypasses the cushion; armoury gate no longer
    requires advanced solar, air plant, radar, or mobile army; T2 is ordered at
    the 4:30 gate (logs `t2 plan: lab ordered/complete`).
  - Starter-factory discipline: one land lab before T2. Air, naval, hover and
    extra land factories are gated until the T2 lab exists; pre-T2 energy,
    converters, nano, defenses and AA have compact caps.
  - Base clustering: energy generators pack around the nearest economy anchor;
    converters pack tightly against that power cluster; AA and turrets cluster
    around the factory/economy anchors; extra factories pack near the first
    factory; only one base radar is built, with further radars only for
    uncovered far extractors (advanced radar for the second).
  - 35th `cluster-layout` and 36th `cortex-fast-t2` mock scenarios; T2 verified
    ordered at 270 s and completed before 7:00 at Cortex 32 metal/s income.

## Mock test

`tests/mock_test.cpp` loads the Linux `.so` with `dlopen` and runs one hundred thirty-four fake games with unit defs
modelled on Armada T1/T2/T3 units (including Cortex cheaper decoys, radar, AA turret/unit, nano
tower, base-builder pad, assist drone, limited combat-engineer vs full T2 constructor, advanced
solar, T3 gantry/T3 unit, strategic buildings, resurrector, water/shipyard and an enemy aircraft).
It checks build/command validity, normal economy and reclaim, high-income scaling/strategic/secondary
systems, base/drone guard reassignment, no construction orders from empty-build-list units, water
placement + ships, lobby options, zero snap errors and zero bad commands.

```bash
g++ -std=c++17 -O2 -Ithird_party/recoil tests/mock_test.cpp -ldl -o /tmp/korgai_test
/tmp/korgai_test
```

## License

KorgAI source is GPL-2.0-or-later. The vendored headers under `third_party/recoil/` are from
RecoilEngine and carry their original GPL license.
