# KorgAI Build Plan

Version: 0.10.3
Project: `korgai/`
Package: `dist/korgai-v0.10.3.zip`

## Current build (already in the zip)

- [x] Base position from commander (fixes bots meeting at same spot)
- [x] Faction filtering (`arm` / `cor` / `leg`)
- [x] Real weapon/armed detection + negative-energy solar detection
- [x] Validated build placement (`Map_isPossibleToBuildAt`)
- [x] Dynamic energy / defence / factory targets
- [x] Radar
- [x] T2 lab + T2 constructor/unit production (full construction bot, not limited engineer)
- [x] Per-factory production plans + mixed unit costs + command-queue inspection
- [x] Reclaim nearby features/rocks/trees with metal/energy-need weighting
- [x] Rally -> attack -> defend -> regroup state machine
- [x] Enemy power assessment + retreat when outgunned
- [x] Threat-facing turret placement (decaying threat-grid direction)
- [x] Cortex Moho upgrade at canonical extractor base position (fix midPos shift vs mex denier)
- [x] Allied/enemy extractor-aware metal-spot claiming (3v3 no duplicate mex races)
- [x] Failed-site blocking-feature reclaim cooldown + skip upgrade sites
- [x] Bot/vehicle factory branch (`factorytype` lobby option; auto defaults to bot labs, vehicles can be forced)
- [x] Larger factory queues (4 land/naval, 6 air) and scripted opening/T2/air order rhythms
- [x] Nano tower clusters (12 in opening, scaling toward 24; assist construction/T2 lab)
- [x] Manufacturing building exit apron / minimum distance rule (turrets cannot block factory exits)
- [x] Tightly packed energy buildings (solar/wind blocks), while keeping factories clear
- [x] Wind speed map check: avg > 7 -> packed wind generators, else solar
- [x] Naval water check: deep water + large open-water area (reject tiny ponds)
- [x] Faster eco scaling: 71-step logged opening plan (bot lab, 8 basic + 11 advanced solars,
      9 converters, 12 nanos, 9 light towers, radar, 20 extractors); T2 ordered at 6:30 and
      finished near 8:30; converters tied to energy surplus; minesweeper armmlv/cormlv excluded
- [x] Group attack waves for reinforcements and air groups (stage at rally, push in batches of 3-6;
      air-heavy waves wait for 4)
- [x] Allied human base avoidance via Team_hasAIController
- [x] v0.5.0 mirrored opening: lab -> extractor/solar interleave -> light tower -> converter ->
      two towers -> solar -> tower -> solar -> advanced solar -> radar -> interleaved tower/
      extractor/advanced-solar/nano/converter steps through T2; power deficits still jump queue
- [x] v0.6.0: opening emergency preemption; enemy composition/lost-building/threat memory;
      stats-based fight estimate and AA-aware air targeting; adaptive production after opener;
      lost extractor reclaim priority and defence refill
- [x] v0.6.1: proportional local/full defence dispatch; air strike risk hold and loss abort;
      constructor-only retreat; factory constructor-head stop and queue depth under base attack
- [x] v0.6.2: LOS/radar contact classification; remembered enemy structure list; attack-origin
      memory; analyzer parsing for v0.6.x events; radar-contact and contact-memory scenarios
- [x] v0.6.3: payback/ETA builder scoring from discovered stats + actual spot travel; cost/build
      time crew caps with join-when-worth-it; far-builder escorts with AA/raider selection
- [x] v0.6.4: fight ledger health-exchange calibration of attack-retreat ratio; explicit per-tick
      squad role ownership and role log; armed-danger/role/finishability focus target priority
- [x] v0.6.5: spend profile from metal/energy bank fill, active sites and visible home threat;
      builder/army production target multipliers; budget-derived constructor portfolio caps and
      production target log; army-gap queue priority
- [x] v0.6.6: layered defence approach lane with heavy-tier forward towers; AA-capable air fighter
      intercepts; anti-nuke-aware strategic nuke target selection and logging
- [x] v0.6.7: split lifetime command/peak/tick metrics line; per-tick perf slice averages with
      collection stage; analyzer status-schema fix plus metrics/perf parsing
- [x] v0.6.8: shield generator discovery/callbacks and uncovered-value shield-network placement
      with threat-facing anchors and shield placement log
- [x] v0.6.9: elite T2/T3 ground and AA tower tier detection/selection; value + threat priced AA
      anchor demand; corrected elite-AA accounting
- [x] v0.6.10: allied static-structure observation and quiet-base ally defense support dispatch
- [x] v0.6.11: dedicated naval group target/patrol handling for water-only combat ships
- [x] v0.6.12: weapon-range-aware artillery/skirmish stand-off formation destinations
- [x] v0.6.13: uncovered-value anti-nuke coverage placement across high-value base anchors
- [x] v0.6.14: nuke saturation logic against anti-nuke-covered target clusters
- [x] v0.6.15: damaged aircraft retreat to nearest own air plant with air retreat log
- [x] v0.6.16: emergency resource sharing to critically starved allied teams + share log
- [x] v0.6.17: raid economy-target safety pricing around enemy defences + raid choice log
- [x] v0.6.18: independent air strike target orders + anti-nuke/shield target bonuses
- [x] v0.6.19: coastal AA coverage near shipyards and heavy/elite coastal ground tower tiers
- [x] v0.6.20: LRPC strategic target priority for shields, anti-nukes/nukes and heavy/economy
- [x] v0.6.21: damage-urgency and critical-value repair priority with pre-market repair preemption
- [x] v0.6.22: defer gantry/fusion/advanced-fusion/LRPC/nuke under ground threat near base
- [x] v0.6.23: fighter intercept priority for enemy bombers/heavy aircraft and nukes
- [x] v0.6.24: mass enemy air (4+) triggers early 3:00 T2 emergency gate
- [x] v0.6.25: nano towers repair damaged nearby critical buildings when idle
- [x] v0.6.26: forward field reclaim around far constructors + pre-market field reclaim preemption
- [x] v0.6.27: value-aware resurrection wreck priority + resurrect priority log
- [x] v0.6.28: include queued combat roles in multi-factory production portfolio totals
- [x] v0.6.29: air-strike hold returns aircraft to nearest own air plant
- [x] v0.6.30: T1 land labs favor cheap fodder/raider bodies once T2 lab stands
- [x] v0.6.31: energy-stalled factory selection includes energy cost to prefer low-energy units
- [x] v0.6.32: ground focus prioritizes enemy shields, nuke silos and anti-nukes
- [x] v0.6.33: remembered enemy target scoring penalizes threat-memory clusters
- [x] v0.6.34: anti-nuke stockpile target scales with visible enemy nuke silos
- [x] v0.6.35: independent naval fleet budget decoupled from land army cap
- [x] v0.6.36: independent air wing budget decoupled from land army cap
- [x] v0.6.37: defer obsolete T1 building reclaim until five fusion reactors exist
- [x] v0.6.38: fix T2 constructor recognition, early T2 extractor upgrades, and builder retreat task cleanup
- [x] v0.6.39: full base defence selects all combat units in clustered fighting groups; outer-extractor towers
- [x] v0.6.40: economy-first big-map expansion, compact defense, air plant fix, production continuity, Moho priority
- [x] v0.6.41: fix T2-site adoption, queue-clear regression, air/Moho stall, opening rewind and lone-scout full recall
- [x] v0.6.42: reference-scaling strategy pass: full-map expansion, 110-builder constructor swarm, nano/power scaling, builder survival and Moho priority
- [x] v0.6.43: reference-inspired economy pass: gain/cost builder market with persistence/roles/congestion, spot-race expansion and map-share pressure, EMA/pending converter sizing, bank-spill constructor floors and rolling factory queues
- [x] v0.6.44: army/defense/air/tech pass: squad state machine, calibrated fight model and unit track record, arrival-time threat map, defense arrival priority, independent raid windows, air wing massing and memory, value-based T2/fusion timing
- [x] v0.6.45: intel/late-game/perf pass: remembered threat-grid decay and strategy/counter-mix memory, remembered raid targets, intel/unit-track diagnostics, high-ground LRPC placement, gantry carry threshold
- [x] v0.6.46: priced job terms, builder wage/feed/horizon, spot-heat expansion ledger and crew-cap diagnostics
- [x] v0.6.47: cover/influence field, predicted mobile-group intel and enemy-economy estimate, air worth/loss abort, squad avgHp diagnostics
- [x] v0.6.48: central site registry adapter, duplicate/adoption/contested counters, road-heat/claim-rate/growth-priced expansion picks and logs
- [x] v0.6.49: energy price/deficit model, displaced upgrade-stream charge on fusion projects and T2 derived diagnostics
- [x] v0.6.50: persistent factory sent-order ledger, upgrade hands in constructor floor, factory floor/queue diagnostics
- [x] v0.6.51: squad local power assessment and calibrated whole-squad fallback, lethal-dose focus fire with secondary targets
- [x] v0.6.52: asset-protection defense share, choke-probe anchor weighting and defense-plan diagnostics
- [x] v0.6.53: air-plant marginal valuation, enemy-air-scaled fighter production, route AA risk and air-wing state diagnostics
- [x] v0.6.54: information-value scout selection, remembered economy strategy influence and combat health diagnostics
- [x] v0.6.55: per-tick spot-claim cache, static terrain memoization and perf diagnostics
- [x] v0.6.56: review bug fixes (squad assessment, focus fallback, enemy economy/air intel dedupe, factory order retirement, air-plant log, coastal defense) and cleanup of external names/paths
- [x] v0.6.57: security/bounds review: callback count caps and null guards, strict-weak-order sort comparators, spatial/vision/map bounds hardening, spot-loss bounds check, coastal AA fallback, stale-map pruning
- [x] v0.7.0: radical throughput economy, local raid isolation, map front staging/chokes, allied fortification and status telemetry
- [x] v0.10.3: second CPU audit: cached def flags/names and unit team/def lookups, per-tick neutral-unit cache, nano guard-target cache, enemy spatial grid for strategic/raid/air/builder-safety queries, formation terrain cache + duplicate probe removal, cached/reusable land-corridor BFS, enemy water cache, remote-asset outer threat scan, spot heat index; 135 mock scenarios pass; warning-clean.
- [x] v0.10.2: CPU guardrails: wall-clock soft/hard tick budgets, adaptive builder batch and placement cell limits, deferred placement/pending/spot scans, fair rotation on defer, optional stage skip on overloaded ticks, `placeCap=`/`builderCap=`/`cpuGuard=` perf telemetry, slow-callback guardrail test; 135 mock scenarios pass; warning-clean.
- [x] v0.10.1: CPU/playability fix: shared per-tick spot-claim cache in placement scans, bounded/cached placement failures, T2/nano/defense/AA search caps and retry cooldown, feature scan/meta caches, rotated idle-builder batches, `placeCells=` perf telemetry; 134 mock scenarios pass; warning-clean.
- [x] v0.10.0: BAR three-legged economy guide: startup queue 2 mex -> generator -> 3rd mex + generator -> lab -> 2 turrets + energy storage; constructor/raider/resurrect/second-constructor factory rhythm; single T1 lab with turret build power and storage discovery (energy/metal); early converter cap 2; T2 gate 6 min + bank/reclaim >=1000 + 20 metal/s + 300 energy/s; T1 lab/spare solar/early converter bank reclaim with permanent T1 lab retirement; Commander/T1 construction assist on T2 mex upgrades; fusion stepping stones and AFUS build-power gate (20 turrets / 4000 BP, 2 fusions, advanced converters); turret count rule 1 per 100 E/s and 5 metal/s; heavy-project factory batch pause (max 2 min); 134 mock scenarios pass; warning-clean.
- [x] v0.9.0: air economy/strategic targeting over visible/remembered structures and blind spots with AA route pricing and hold-when-worthless; per-metal square-law counter-mix in factory selection from seen enemy unit defs; recon scouting trips to unobserved enemy-half metal spots; resurrection bots scavenge front wreck fields; 130 mock scenarios pass; warning-clean.
- [x] v0.8.0: economy harassment + army control: static/remembered economy raid targeting with blind enemy-half metal spot fallback and sticky goals (no mobile support chasing, raids during outmassed holds), decaying enemy field-army peak massing hold with deadline/caution, rearward tower retreat rally, nano-to-active-factory support, weapon-reach outer extractor tower coverage scaled by recent losses, constructor production cap 64, massing/retreat/raid-blind telemetry; 126 mock scenarios pass; warning-clean.
- [x] v0.7.1: loss-log recovery: quota-limited direct core priorities with market reserve, nano-floor priority, T2 constructor advanced power/fusion/upgrade rotation, actual T2 power switch and basic emergency bridge, deficit-only energy guard exempting power producers, local raids do not block constructors or collapse queues, gradual T2+nano-gated factory scaling, rebalanced nano/mex targets, single air plant without enemy air, capped builder escorts
- [x] v0.1.20 long-game analysis (44–57 min reference logs): raised long-game caps for nano farms
      (habitat up to 80), converters (40), adv solar/fusion, nuke silos (20), LRPCs (8), gantries (8),
      air/naval factories, AA/defence; larger attack waves (up to 12; air waves scale with air
      factories) and raid groups up to 8
- [x] v0.1.19 build-order comparison: heavy/anti-swarm secondary tower (armbeamer/corhllt) mixed with
      LLT, higher defence scaling (3 + mex/2 + income/25 + danger), nano scaling up to 16,
      advanced-solar scaling up to 7 with reduced late basic-solar target
- [x] v0.1.26 economy/production scaling: income-scaled T1/T2 labs, air/naval plants, constructors,
      queues, aggressive mex expansion with BFS land reachability and island hover/naval/air
      constructors, high wind/converter scaling, delayed fusion/nuke/LRPC/gantry thresholds
- [x] v0.1.18 one-land-lab policy + T2 built near the single lab; nano base build towers prioritized
      instead of duplicate labs; guaranteed early base laser tower + AA tower (scaling up with base
      and enemy air), base-ring placement, and explicit support rotation so defence/nano/tech never
      starve behind economy

## Phases

### Phase 1 — Scouting + threat map
- [x] Fast raider scout element sent when no enemy is visible (1-2 fastest raiders)
- [x] Map search waypoints: mirror enemy base first, then grid sweep; army moves on after clearing a base
- [x] Remember seen enemy units and approximate positions briefly (decaying threat grid)
- [x] Coarse spatial threat grid from visible enemies (power-weighted, ~10s memory)
- [x] Use threat grid for defence placement, safer expansion (soft score + hard skip of extreme
      threat), outer-extractor response and threat-aware army route detours.

### Phase 2 — Defence line
- [x] Build turrets along the enemy-facing approach in successive forward/mid/rear lines, not just
      one ring
- [x] Add AA turret and AA unit production when enemy air is seen
- [x] Wider radar network + static jammer coverage (outer-extractor radars, threat-direction jammer)
- [x] Refill destroyed defences / replace lost extractors automatically via dynamic targets
- [x] Cover outer extractors with local turrets and pull the army to defend attacked outer extractors

### Phase 3 — Air branch
- [x] Detect T1/T2 air plants from air combat units in their build options
- [x] Build the first T1 air plant after T2 completes, a second at strong income, and the
      advanced air plant after a completed fusion reactor and high income
- [x] Produce fighters/AA, gunships/raiders, bombers and air scouts by role mix
- [x] Detect enemy air and shift production to fighters/dedicated AA
- [x] Air units share the army squad/attack gate (grouped strike, no lone trickle)

### Phase 4 — T3 / heavier tech
- [x] Detect T3 gantry by faction names (`armshltx` / `corgant` / Legion `leggant`) and cost tier
- [x] Build gantry after T2 once fusion and a large nano base exist at strong income
- [x] Produce role-mixed T3 units from gantry build options
- [x] T2 constructors upgrade finished T1 extractors to real Moho (`armmoho`/`cormoho`/`legmoho`);
      armed T1.5 Exploiters (`armamex`/`corexp`) are excluded via extraction-rate check

### Phase 5 — Smarter economy & reclaim
- [x] Reclaim features near base with metal/energy-need weighted scoring (energy short -> energy
      features; metal stalled/low -> metal features; value bonus capped)
- [x] Resurrection bots where available (`armrectr`/`cornecro`/`legrezbot` produced once and used on
      wreckage near base via `COMMAND_UNIT_RESURRECT_AREA`)
- [x] Track low-energy state and prioritise energy reclaim; converters built from durable energy
      surplus (up to 9 basic before T2, advanced converter after T2 power switch)
- [x] Keep expanding extractors across the map: soft threat scoring + 20k range + alternating
      expansion/support; outer extractors get turret cover and army response
- [x] Replace destroyed extractors automatically via continuous unclaimed-spot expansion
- [x] T2 extractor upgrades from T2 constructors with failed-site backoff/retry elsewhere
- [x] Build power scaling: constructor-heavy opening rhythm (up to 64 builders; T1/T2/air targets
      32/14/30), deeper queues, nano support + commander base-builder/drones re-pointed to factories

### Phase 6 — Smarter combat
- [x] Combat unit roles from stats/table: raider / assault / skirmish / riot / artillery / heavy / AA
- [x] Pick production mix based on visible enemy air / heavy / artillery composition
- [x] Focus fire weighted by lower health / higher threat value + enemy air priority for AA squads
- [x] Pull badly damaged units back to base for repair
- [x] Split off raid group to hit enemy economy while main army holds front
- [x] Retaliatory raids on enemy constructors/extractors (raider target scoring biases)

### Phase 7 — Long-term
- [x] Sea/naval support on water maps: detects valid deep-water shipyard site, builds shipyard and
      ship units (basic fleet)
- [x] Nukes/anti-nukes/LRPC: fusion reactors, anti-nuke stockpile, nuclear silo stockpile + launch,
      long-range plasma artillery, with high-income scaling and enemy-nuke detection
- [x] Fixed Superior difficulty (no difficulty selector); lobby options `aggression`
      (defensive/normal/aggressive) and `factorytype` read via `SkirmishAI_OptionValues_getValueByKey`
- [x] Training/tuning loop foundation: structured status + end-of-game summary logs and
      `tools/analyze_log.py` offline parser/report with tuning hints (full replays/ML later)

## Launch / test procedure

1. Close BAR completely.
2. Use updated zip:
   ```
   dist/korgai-v0.10.3.zip
   ```
3. Copy to Windows, extract, run **`Install.bat`**.
4. Start a skirmish: e.g. **KorgAI vs KorgAI** on Comet Catcher Remake or a standard map, 1v1 or 2v2.
5. Play ~10–15 minutes if possible, then send:
   - `infolog.txt` from BAR (`<BAR>\data\infolog.txt`)
   - especially all lines containing `KorgAI:` or `SkirmishAI`
   - map name, opponents, and what looked wrong/weak.

## Notes

- Without game logs we test against RecoilEngine source and the mock harness
  (`tests/mock_test.cpp`); real logs tune thresholds/unit mix and validate in-game behavior.
- Current mock run (all 15 scenarios PASS, zero bad commands, zero unsnapped positions):
  - normal T1 economy/reclaim (`build=48 fight=167 reclaim=94`)
  - high-income (120/s) air scenario: `advFactory=1 t2Ctor=4 t1Ctor=5 advMex=4 fusion=2 anti=1
    nuke=1 lrpc=2 rez=1 gantry=1 t3=6 advEnergy=3 airFactory=1 airUnit=5 conv=6 jam=2 def=4`,
    base-builder pad + assist drone reassigned from commander to factory, no armfark/exploiter
    misuse, no construction orders from empty-build-list support units, stockpile/launch orders fired
  - scouting, raid, silent-rejection recovery, persistent-rejection recovery still PASS
  - water scenario builds shipyard + ships (`navalFactory=1 ships=4`)
  - lobby options scenario parses `aggressive`/`vehicles` into `diff=2 aggr=2`, ignoring stale difficulty
  - Cortex Moho scenario with simulated off-centre `cormex` midPos + mex-denier gadget builds 4
    cormoho upgrades with zero denials; vehicle scenario builds 4 vehicle plants + T2 vehicles;
    allied-spot scenario issues zero mex orders on an ally-held spot; nano cluster assertion passes
  - wind scenario (avg 12) builds 7 packed wind generators and 0 solar; pond scenario builds 0
    naval factories; human-base scenario places 0 orders within 500 elmos of a human ally base;
    factory exit apron check reports minimum clearance 222 elmos; early-eco scenario reaches
    7 power plants, 4 mex and 1 factory within 1200 frames; high-income scenario builds 14 converters
- v0.1.13 fixed the scheduler overwrite bug: `assignBuilderTasks` ran `doExpand()`/`doSupport()`
  after opening logic and replaced solar/lab commands; guarded with per-builder pending checks plus
  snapped positions; mock engine simulates non-shift order replacement.
- v0.1.14 fixed real v0.1.13 feedback: wrong T2 mex was Exploiter (`corexp`/`armamex`) not Moho;
  wrong T2 constructor was limited combat engineer (`armfark`/`corfast`) not `armack`/`corack`;
  constructor counts/status inflated by drones/pads/resurrect bots; base-builder pad stuck guarding
  commander; T2 labs packed too tightly; fusion/nuke/antinuke/LRPC never reached over mex-upgrade
  priority starvation; nuke and antinuke present in pickers already but never produced by the wrong
  constructor. All fixed and regression-tested.
- v0.1.15 fixed the v0.1.14 3v3 log failures: Cortex `cormoho` upgrades were sent at the shifted
  model midpoint and denied by BAR's mex-denier gadget (1043 failures, zero Cortex Moho upgrades) —
  now recover canonical base position from the metal spot; `armmex`/`cormex` duplicate expansion
  on allied-held spots now skipped via allied extractor tracking; failed-site reclaim spam
  suppressed with per-feature cooldown and upgrade-site skip; bot-only factory selection replaced
  with stable random bot/vehicle branch + `factorytype` option; T2/T3 queues deepened to 5; nano
  towers now form clusters of 4 (up to 8 with nuke silo, 4 near silo) and assist unfinished nearby
  construction before guarding factories.
- v0.1.16 fixed the v0.1.15 Supreme Isthmus log + screenshot feedback: factory exit blocked by
  turret (exit apron rule), tiny-pond naval bases (deep/area water check), always-solar energy
  (wind > 7 switches to packed wind generators), slow eco scaling (early mex priority, earlier
  adv solar/fusion, more converters/nanos, armmlv no longer counted as constructor), trickling
  reinforcements/air (staged attack waves), and building inside human ally bases (human-team
  detection/avoidance).
- v0.1.17 fixed the v0.1.16 Comet Catcher 2v2 resource build-up failure: KorgAI had only 2 power
  plants from 1.5 to 6 minutes while energy usage exceeded income. Root cause was task priority
  (early mex/extra factories/T2 before energy). Now the opening fills 6 solar / 4 wind first,
  power deficits build cheap generators before any other task, converters scale to 14 and are
  prioritized ahead of optional structures, then metal expansion/T2 follow.
- v0.1.18 fixed the v0.1.17 2v2 log: KorgAI built zero static defence/AA/nano for 11 min
  (starved behind doSupport economy), built duplicate T1/T2 labs, and had no counter to air raids.
  Now single T1 lab -> base nano tower -> base AA + laser tower -> T2 beside the T1 lab -> more
  nano clusters/turrets; doSupport rotates eco/strategic/mex upgrade.
- v0.1.19 from reference game logs: early builds use one T1 lab, many nano towers and mixed
  light/heavy laser towers, scaling advanced solar and metal makers heavily before late T2.
  KorgAI now adds heavy anti-swarm towers (armbeamer/corhllt), raises defence target
  (3 + nMex/2 + income/25 + danger), scales nanos to 16 and prioritizes adv solar over late
  basic solar spam.
- v0.1.20 from 44–57 minute reference games: long games show huge nano farms (24–167),
  mass nuclear silos (up to 34), adv solar/fusion/metal-maker scaling, heavy defence grids, and massed
  air strike waves (6–118 bombers). Raised KorgAI long-game scaling caps and wave/raid batch sizes.
- v0.1.21 bug-check pass: fixed neutral-nanoframe duplicate pending bug (pending erased while
  nanoframe hidden from getFriendlyUnits; expensive builds also timed out mid-construction), fixed
  metal spot scan running before base discovery, hardened commander/faction detection against
  effigy units, tightened pending radius 40->24, pruned stale maps; added 2 regression scenarios.
- v0.1.22 from long-game reference logs: added T2 advanced construction turret support (up to 24),
  radar scaling with income, peacetime fighter mix in air factories, and mass nuclear volleys
  (target highest-value visible cluster, synchronized launch sized to nearby anti-nukes).
- v0.1.23 additional long-game findings: heavy AA tower mix, late-game T2 factory scaling
  (2nd at 150+ income, 3rd at 320+), jammer scaling up to 4, and distinct air-strike target
  selection (valuable low-AA targets, avoids enemy AA/aircraft).
- v0.1.24 from long-game findings: advanced radar tier selection/building at 2+ radars and 50+
  income, plus pending-aware light/heavy tower and radar selection to prevent one-tick bulk
  ordering of only the cheaper tier.
- v0.1.25 from Supreme Isthmus 2v2 logs: energy deficit now drives emergency power scaling and
  earlier first converter; support task categories rotate fairly so radar, converters, Moho
  upgrades, strategic buildings, AA and nano towers cannot starve each other; T2 lab prefers a
  nano-tower build-range site; hover plant/constructor and naval/hover island expansion across
  water; Cortex/Arm/Legion aircraft roles added (fixes Cortex air plants spamming scouts) and
  earlier air plant when enemy aircraft appear.
- v0.1.26 economy/production scaling pass: fixed land-factory accounting so extra T1/T2/air
  factories scale with income (60-420+ metal/s), raised constructor/nano/converter/queue scaling,
  added BFS land-reachability so expansion claims connected land/isthmus spots while hover/naval/
  air/amphibious builders take islands, scaled wind/converters much higher, delayed fusion/nuke/
  LRPC/gantry until late income, extended T2 nano-range placement to all nearby towers, and added
  a 20th mock regression scenario for mex/factory/wind/converter/unit scaling.
- v0.1.27: fixed `contains("win")` selecting `armpw_wings` as Arm power generator (zero-power bug);
  hardcoded opponent-style opening (lab first -> solar bootstrap -> 4 power -> nano -> mexes ->
  defenses -> converter -> air plant -> radar -> second nano), locked T2 behind 6 minutes + basics +
  army, delayed extra T1 labs to 140+ income, added Arm energy and opening regressions (21 scenarios).
- v0.1.28: difficulty defaults to hard in code and AIOptions (unknown/missing values also hard,
  accepts `hardest` alias); hard uses 1.30x effective-income decision scaling across expansion,
  factories, constructors, support/defense/converter/nano targets and commits to pushes earlier
  (0.85x attack threshold); easy 0.80x/1.15x, normal 1.0x. No resource cheats. Scenario 1 asserts
  default difficulty=hard.
- v0.1.29: single fixed Superior difficulty; removed difficulty option from AIOptions.lua and
  option parsing; old difficulty values ignored; logs `difficulty=superior` (`diff=2` in periodic
  status), same 1.30x decision scaling and 0.85x attack threshold; tests assert Superior default
  and stale-option ignore.
- v0.1.30: persistent dedicated worker roles (Extractor/Power/Converter/Support; water/air/hover/
  naval builders always Extractors), extractors claim nearest unclaimed spots continuously then
  Moho upgrades, power worker keeps turbines/solar/adv power flowing, converter worker keeps
  makers running, island preference softened to 0.60x so no cross-map treks, vehicle plants pick
  land armcv/corcv over amphibious armbeaver/cormuskrat, T1 constructor target 2-9 with queue 2,
  opening nano/air/radar deadlock fixed; 22nd mock scenario validates 20-mex worker-role scaling.
- v0.1.31: deep economy/base/AA pass from the 18-minute log: dense/wider placement, slope/hill
  checks, generator spacing, nano/AA/def scaling, wind cap and early adv-solar/fusion via Power
  workers, Support workers skip eco and don't expand, T2 Moho priority + extractor alternation +
  long failed-mex blacklist + 6km expansion cap + water-map air constructors (2), allied resource
  sharing, strict T2/T3/LRPC/nuke gates (fusion+nano+income), stronger fighter/mobile-AA response;
  23rd mock gates scenario validates no second T2/T3 without fusion.
- v0.1.32: matched opponent 20-45 nanite tower / early fusion / 16-18 AA / 9-27 radar sequence:
  nanos scale 4+2x production + income tiers to 60 with 5/16 Support workers and double support
  rotation slot; Power workers 2 solar -> 6 basics -> adv solar from eff22 (to 34) -> fusion from
  eff85 after 2 adv solar -> up to 12 fusion; radar up to 28; stricter T2/T3/nuke fusion+nano gates.
- v0.1.33: commander build radius 750 + max home-elevation+70; commander stuck-walking recall
  (stop, blacklist site, move home); slope/footprint rejection; 24th mock hill scenario; advanced
  T2 land constructors preferentially Support/Extractor so strategic buildings/Moho run; LRPC
  placement fallback widened.
- v0.1.34: fixed commander stuck-recall false positives while building; active build commands,
  nearby unfinished/damaged structures and positive commands are never interrupted; 25th mock
  scenario tests long commander construction completes with zero recalls.
- v0.1.35: code review fixes: all factory queues depth 2 (no constructor burial behind 4-5 combat
  orders on T2/air/naval), removed global T2 upgrade preemption so T2 Support reaches strategic
  fusion/anti-nuke/gantry, tighter commander working margin, eliminated float loop counter/dead
  store/warnings; 26th resource-sharing mock scenario; warnings/clang-tidy/ASan clean.
- v0.1.36: fixed long-build timeout at 2 min/8 min dropping gantry/fusion/nuke/LRPC tasks; timeouts
  now scale with cost (2/4/10/20 min), footprint-aware nanoframe detection, active site tracking and
  builder resume/assist up to 3 workers for expensive unfinished structures.
  27th mock scenario covers long offset gantry build with builder loss and resume.
- v0.1.37: removed commander stuck-walking/far-from-base recall entirely after v0.1.36 log showed
  it interrupting the first bot lab build; 28th mock scenario verifies long commander lab build has
  zero recalls and one lab order.
- v0.1.38: constructor-swarm scaling to match old opponent logs (60-66 live builders): global
  builder target 2+mIncome/7+minutes (cap 72), per-type caps 24 T1 land / 20 T2 land / 32 T1 air /
  16 T2 air / 4 naval / 4 hover / 2 gantry, resurrect bots scale 1-5; air scenario asserts >=10
  T1 land + >=10 T2 land constructors.
- v0.1.39: diagnosed fresh log as old v0.1.26; fixed Windows installer hardcoded 0.1.24 payload
  and stale-version cleanup; aligned opening order with early opponent observations (converter,
  air plant, second nano, first adv solar, early extractor target to 10 by 6 min); opening test
  asserts adv power, 2+ nanos, 3+ early mexes.
- v0.1.40: fixed v0.1.39 log early-economy regression: neutral allied extractor nanoframe
  detection, 30 s failed-mex retry instead of 10 min, constructor-filled factory queues +
  faster builder target ramp, second factory gated on 4 power/4 mexes/converter/nano/2 defs/
  income>=24, power top-up before optional work; 29th neutral-ally-mex mock scenario.
- v0.1.41: nano towers now placed around base core centroid and scored by build-range coverage
  of factories, power, converters, extractors and strategic buildings; role mix moved to
  6 extractor / 4 power / 4 converter / 2 support; air scenario asserts factory + economy
  nano coverage.
- v0.1.42: construction resource cushion (55% bank + 10s income committed-cost cap, first
  project always allowed), energy-pressure deferral for >200-energy buildings when stored
  energy <8% and not net-positive; active-site helpers bypass budget; 30th budget-cushion
  mock scenario.
- v0.1.43: T2 starvation fix (budget committed ignores cheap <=110m structures), builder cap
  48, tighter structure/defense/radar/AA/nano/converter/factory caps, army metal-value cap
  (advanced factories/gantry x2.5), rate-limited failure logs/scans for lower CPU; 30 mock
  scenarios pass including T2/T3 air scenario (t3=36) and budget cushion.
- v0.1.44: Legion converter discovery fix ("econv" name match; real 4-KorgAI log had conv=-1
  for all three Legion teams); 31st mock scenario `econv-name`; per-tick avg/max CPU
  diagnostic (`KorgAI: perf tick ...`) for the next game log.
- v0.1.45: terrain-safe factory aprons (flat open land, no hill/water within exit keepout),
  open-land rally selection + spread unit gathering + terrain-validated threat detour + 12 s
  stationary combat-unit recovery waypoints; 7-minute T2 plan (4:30 gate, priority over role
  work, ordered/complete logs); silent yield on allied extractor races; 33rd terrain-factory
  and 34th stuck-recovery mock scenarios (34 total).
- v0.1.46: Windows installer custom-path fixes (C:\Games\Beyond-All-Reason detection, path
  resolution for root/data/engine/AI\Skirmish, interactive prompt fallback, Install.bat pause);
  README manual-install layout clarified.
- v0.1.47: installer payload discovery via recursive search / $PSScriptRoot, diagnostic listing
  when missing, handles nested extraction folders; README zip-preview warning.
- v0.1.48: first T2 lab ignores resource cushion (fixes never-T2); gate simplified and ordered
  at 4:30; one starter land factory until T2 (air/naval/hover/extra land factories gated); pre-T2
  defense/eco/nano caps; clustered power+converter+AA and factory+turret+AA placement, factories
  and converters pack near anchors, single base radar (outer-only extras); 35th cluster-layout
  and 36th cortex-fast-t2 mock scenarios (36 total).
- v0.2.0: build speed/converter capacity+efficiency metadata; surplus/capacity converter target;
  factory nano floors (2/4/9) and extra-factory gating; T2 constructor mex upgrade priority;
  footprint-grid block placement for economy/defense/radar; radar 0.45 overlap rule; AA
  demand-driven; failed-site keyed by (defId, cell); implementation checklist file; 37th
  factory-nano and 38th converter-surplus scenarios (38 total).
- v0.2.1: compact scored builder election (walk-aware utility across expansion/economy/nano/
  defense/sense/strategic/upgrade); economy centroid anchor and advanced solar lattice; 38 mock
  scenarios pass, sanitizer clean.
- v0.2.2: weapon/combat worth + role portfolio production from enemy composition, body lag cost,
  T1 fodder phase, workload/site crew scaling, obsolete reclaim, mixer wave join window, formation
  rings, whole-squad retreat/regroup, focus fire attack-unit, LRPC battery, army-field resurrect;
  lattice cluster cap/aisles/tiling; 39th focus-fire and 40th obsolete-reclaim scenarios (40 total).
- v0.3.0: complete staged plan: modular subsystem headers; spatial unit grid; planner spend/ETA
  profiles; enemy-tech/turtle/eco counter strategy; coverage-weighted defense/radar; coastal
  defense and shield generator support; terrain corridor BFS and base axis; per-subsystem perf
  slices and decision counters; 41st radar-coverage and 42nd enemy-tech scenarios (42 total).
- v0.3.1: 8v8 log-driven pass: army metal-value target now scales from income/storage pressure
  and enemy value with advanced factory priority (fixes floating a full bank while ~100 units sit
  idle); defense/AA targets scale with base spread and air threat plus a multi-anchor AA coverage
  placer (no 9-tower cap or single-cluster stacking); first fusion/gantry/LRPC/nuke/anti-nuke/shield
  bypass the construction cushion, gantry placement searches 4200 elmos/relaxed clearance, and
  strategic placement retries are throttled; slope-aware land reachability stops cross-cliff mex
  walks, failed sites are updated/blacklisted longer, neutral-ally extractor upgrades are skipped,
  scavenger assist drone no longer chosen as resurrector; status/pending/defnames diagnostics
  extended; 43rd army-storage, 44th AA-spread, 45th strategic-budget and 46th cliff-mex scenarios.
- v0.3.2: limited-space power switch and street-grid placement: T1 wind/solar/basic converters stop
  after T2 and are reclaimed once T2 power has headroom; advanced converter/solar/fusion and
  detected advanced fusion (`afus`) are built, with a late phase where only advanced fusion adds
  power growth; crossing base walkways on both axes (720 pitch, width from widest fielded ground
  hull) keep non-extractor buildings out of lanes and replace turret-based aisles; 47th
  power-switch, 48th advanced-fusion and 49th street-grid scenarios (49 total).
- v0.3.3: placement pass: footprint-pitch economy/nano blocks with axis-aligned overlap rejection;
  map-corner phased shared street grid; cardinal base-axis snap for grid clusters; heavy-power rear
  band for fusion/advanced fusion with fallbacks; tight nano lattice near plants; 50th
  compact-economy and 51st heavy-band scenarios (51 total).
- v0.3.4: army-first production fix from the 1v1 log: constructor production gated by garrison
  floor, army-ratio cap and one constructor queue slot per factory; T1 land lab yields to
  army/fodder once T2 exists; nearby enemy threat pauses constructors and fills queues with
  defenders with extra home-defence value allowance; wider base-defend radius; 52nd
  army-not-starved and 53rd under-attack production scenarios (53 total).
- v0.4.0: own market/army architecture pass from reference ideas: trip-risk and protection-gap
  utilities (`korgai_market.h`); counter-mix role weighting from observed enemy composition;
  home guard reserve released under base threat; coverage-driven ground defense placement;
  sliced builder work loop; 54th home-guard and 55th defense-coverage scenarios (55 total).
- v0.5.0: fresh 1v1 build-sequence replication: auto now defaults to bot labs; logged 71-step
  opening plan (lab, 8 solar, 11 advanced solar, 9 converters, 12 nano, 9 light towers, radar,
  20 extractors); T2 ordered at 6:30 and finished near 8:30 (enemy-tech emergency stays 3:00);
  T1/T2/air scripted role rhythms, queues 4/6, T1 labs keep mixing constructors/combat after T2,
  builder targets up to 64 and slicing 24/tick; converter steps capped by energy surplus, nano
  scaling up to 24, fusion/air plant gates aligned to the log; reclaim obsolete power/converters
  still works during the opening; 56th opening-sequence scenario (56 total).
- v0.6.0: pre-log combat/intel/defence pass: opening preemption for base threats/recent losses
  (repair/AA/tower cover, no false stalled-step skips); decayed enemy combat-role memory used by
  counter-mix and logged every 90 s; scripted factory rhythms limited to opening orders then
  adaptive role/constructor pricing; stats-based ground/AA fight estimate with static-defence
  and health weights plus air-target AA-DPS scoring; lost-building memory, threat pulse,
  defence/AA refill anchors and lost-extractor reclaim priority; factory apron keeps clear of
  unclaimed metal spots; fixed advanced-nano pending accounting; 57th opening-preempt, 58th
  lost-structure-refill and 59th enemy-memory scenarios (59 total).
- v0.6.1: proportional raid/base defence dispatch using local vs enemy combat power (home guard
  + bounded nearby responders while main wave continues; full recall for core/outnumbering
  threats); air strike AA-risk budget with fighter cover, home hold and 30 s loss abort/return;
  constructor-only retreat from nearby ground enemies; constructor-head queue clearing via
  COMMAND_UNIT_STOP and queue-depth reduction under base attack; 60th air-hold, 61st builder-
  retreat, 62nd proportional-defence and 63rd queue-clear scenarios (63 total).
- v0.6.2: intel/vision pass: public LOS/radar map caching and contact classification; precision
  targeting ignores radar-only contacts; three-minute remembered enemy-structure list for
  scouting/raid fallback; attack-origin memory from sightings/losses boosting defence anchors;
  analyze_log.py parses decision markers/order prefixes/T2 timings; 64th radar-contact and 65th
  contact-memory scenarios (65 total).
- v0.6.3: builder economy/crew/escort pass: ETA priority from def energy/extractor/converter/fusion
  gains, metal+energy cost, build and nearest-spot travel time; crew cap 1-4 by cost/build time
  with travel-vs-remaining-work check; one uncommitted escort for far builders near visible
  threats with AA/raider selection and release logic; analyzer marks crew/escort; 66th crew-join
  and 67th builder-escort scenarios (67 total).
- v0.6.4: combat calibration/squad ownership/target priority pass: bounded fight ledger from own
  and LOS enemy combat health delta while engaged; explicit per-tick roles (main/local/guard/
  scout/raid/escort/hold) with analyzer reporting; focus target armed-danger/role/finishability
  scoring and aaDps-aware AA focus; 68th fight-ledger, 69th target-priority and 70th role-ownership
  scenarios (70 total).
- v0.6.5: spend split/production targets pass: SpendProfile uses metal/energy fill, active-site
  load and home threat ratio with builderNeed/armyNeed multipliers; constructor per-type targets
  derived from global budget; builder and army value targets scale; urgent army gap avoids leading
  empty queues with constructors; production targets log/analyzer; 71st spend-bank and 72nd
  spend-threat scenarios (72 total).
- v0.6.6: defence/air/strategic depth pass: forward+shoulder defence lane anchors from visible
  approach and attack origins with heavy tier on lane; air fighters intercept visible enemy
  aircraft even under strike hold; nuke targeting discounts anti-nuke-covered clusters; analyzer
  marks defense_lane/air_intercept/strategic_target; 73rd defense-lane, 74th strategic-target and
  75th air-intercept scenarios (75 total).
- v0.6.7: measurement cleanup: shutdown metrics line with split structure/factory/utility order
  counts, losses, peaks and lifetime tick timing; perf slices include collect phase and log
  per-tick averages with sample count; fixed outdated analyzer status schema and added metrics/perf
  parsing; 76th metrics-cleanup scenario (76 total).
- v0.6.8: shield-network pass: public shield callbacks mock coverage; tryShield scores factory/
  economy/home/approach anchors by uncovered protected building value within discovered radius,
  spreads extra shields and logs shield placement; analyzer marks shield_placement; 77th
  shield-network scenario (77 total).
- v0.6.9: defence tier pass: discover elite T2/T3 static ground tower and heavy AA tiers above
  light/heavy; select them under T2 tech/income/tower count/enemy air including lane anchors;
  price AA anchor wants by protected building value and threat; count elite AA as AA not ground
  defence; analyzer defense_tier; 78th defense-tiers scenario (78 total).
- v0.6.10: team-play pass: remember ally static structures; dispatch small support element to a
  visible attacker on a nearby ally structure only when own base is quiet and main wave is not
  attacking; exclude support units from main wave; ally defense log/analyzer; 79th ally-defense
  scenario (79 total).
- v0.6.11: naval control pass: water-only combat ships target visible enemy ships/water targets
  or patrol a water rally near the shipyard, skip land rally/water-corridor logic, retreat to the
  water rally when damaged; naval group log/analyzer; 80th naval-group scenario (80 total).
- v0.6.12: combat micro pass: artillery/skirmish units stop on a stand-off ring derived from
  discovered weapon range (72% range, 180-620 clamp) on their approach side with lateral spread;
  81st artillery-standoff scenario (81 total).
- v0.6.13: strategic coverage pass: anti-nuke placement scores high-value base anchors by
  uncovered protected building value within intercept radius, spreads systems, logs placement;
  analyzer marker; 82nd antinuke-coverage scenario (82 total).
- v0.6.14: strategic strike refinement: nuke target scoring lifts anti-nuke discount when ready
  silos can saturate the cover, retaining uncovered-value choice otherwise; 83rd nuke-saturation
  scenario (83 total).
- v0.6.15: air survival pass: damaged aircraft retreat to nearest own air plant instead of base
  center, home fallback, air retreat log/analyzer, 84th air-retreat scenario (84 total).
- v0.6.16: team economy pass: emergency donor mode for critically starved allies (<15% storage)
  while keeping >=45% reserve, overflow sharing unchanged, resource share log/analyzer, 85th
  resource-share-critical scenario (85 total).
- v0.6.17: raid safety pass: price nearby enemy combat/static defence in economy target score,
  log chosen raid target/danger, analyzer marker; 86th raid-safety scenario (86 total).
- v0.6.18: air strike targeting pass: air units attack their separately scored air focus
  (value/AA-risk) instead of generic ground focus; anti-nuke/shield bonuses; air target log/analyzer;
  87th air-target scenario (87 total).
- v0.6.19: naval defence pass: coastal AA near water point under enemy air with tier escalation,
  heavy/elite coastal ground tiers, coastal job air priority, log/analyzer, 88th coastal-defense
  scenario (88 total).
- v0.6.20: LRPC targeting pass: strategic bonuses for shields/nukes/anti-nukes/artillery/heavy/
  economy and strategic neighbors; lrpc target log/analyzer; 89th lrpc-target scenario (89 total).
- v0.6.21: repair priority pass: urgency/critical-value repair scoring, critical pre-market
  preemption, repair priority log/analyzer, 90th repair-priority scenario (90 total).
- v0.6.22: threat-aware strategic deferral: skip gantry/fusion/adv-fusion/LRPC/nuke under ground
  threat near home, keep anti-nuke/shield/defence; log/analyzer; 91st strategic-defer scenario
  (91 total).
- v0.6.23: air defense targeting pass: intercept bomber/heavy/nuke priority over closer
  fighters/scouts; 92nd air-intercept-priority scenario (92 total).
- v0.6.24: air-tech urgency pass: mass enemy aircraft counts as tech pressure for early T2;
  93rd air-tech-urgency scenario (93 total).
- v0.6.25: nano repair pass: idle nano towers repair damaged nearby buildings prioritizing
  critical/hurt targets; nano repair log/analyzer; 94th nano-repair scenario (94 total).
- v0.6.26: field economy pass: reclaim search includes far builder local field, preempt optional
  jobs for nearby field features, log/analyzer, 95th field-reclaim scenario (95 total).
- v0.6.27: resurrection value pass: prioritize high-cost/heavy wrecks over closer cheap ones;
  resurrect priority log/analyzer; 96th resurrect-priority scenario (96 total).
- v0.6.28: production coordination pass: queued combat roles included in roleHave so factories
  avoid duplicate role overshoot; 97th queued-role-balance scenario (97 total).
- v0.6.29: air hold retreat pass: held aircraft return to nearest air plant; helper shared with
  damaged aircraft retreat; 98th air-hold-retreat scenario (98 total).
- v0.6.30: production composition pass: T2-era T1 fodder bias; 99th t1-fodder-bias scenario
  (99 total).
- v0.6.31: production energy-awareness pass: power-stall detection and energy-cost-weighted
  effective unit cost; 100th energy-stall-production scenario (100 total).
- v0.6.32: ground focus strategic priority pass for shields/nukes/anti-nukes; 101st
  ground-focus-strategic scenario (101 total).
- v0.6.33: scouting safety pass: threat-memory penalty and shield bonus for remembered enemy
  structures; 102nd memory-safety scenario (102 total).
- v0.6.34: strategic defense reserve pass: scaled anti-nuke stockpile target and log/analyzer;
  103rd antinuke-stockpile scenario (103 total).
- v0.6.35: naval production pass: independent fleet value target/log/analyzer; 104th
  naval-fleet-cap scenario (104 total).
- v0.6.36: air production pass: independent wing value target/log/analyzer; 105th air-wing-cap
  scenario (105 total).
- v0.6.37: real-log regression fix: premature obsolete solar/basic-converter reclaim in a
  no-fusion game caused reclaim/rebuild loops; gate obsolete reclaim on 5 fusion reactors, log
  obsolete reclaim, update scenario 40 and add 106th reclaim-gate scenario (106 total).
- v0.6.38: real-log fixes from the 2026-12-28 Comet Catcher loss: recognize T2 constructors whose
  build options are T2 (corack/armack), allow T2 extractor upgrades before opening timeout, and
  make builder retreats short local dodges that clear stale pending sites; 107th T2-constructor
  detection and 108th builder-retreat-task scenarios (108 total).
- v0.6.39: base-defence/fighting-groups/outer-tower pass: base attacks within 1800 of home commit
  every combat unit to defence; persistent squads of four (max six) cluster rallies and attack
  approaches around flank anchors while the main squad focuses the target; uncovered outer
  extractors get a dedicated cheap tower even after the base tower target is met; 109th
  base-full-defence, 110th attack-fighting-groups and 111th outer-tower-saturated-base scenarios
  (111 total).
- v0.6.40: real-log economy/expansion/air/anti-tower-spam pass: economy-first opening with
  front-loaded mex targets (up to 27), compact early wall (4 ground + 2 AA) and lower pre-T2
  defense caps; early big-map second factory, post-T2 third line and air plant no longer blocked on
  a T2-lab nano cluster; capped outer-extractor towers (1-6) and far-extractor coverage anchors;
  ground-only production stress with standing-tower raid coverage so lone raiders do not clear
  factory queues or stall constructor output; T2 constructor Moho upgrades prioritized before
  routine opening work with redundant terrain check removed and `mex upgrade` log/analyzer; stronger
  T1 fodder bias; 112th big-map-opening, 113th air-plant-no-nano-cluster and 114th
  mex-upgrade-priority scenarios (114 total).

- v0.6.41: real-log Comet Catcher Remake loss fixes:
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

- v0.6.42: reference-scaling strategy pass: no fresh v0.6.41 log was present, so the latest
  v0.6.40 log was compared against the reference AI (which reached 22-28 mex, 138-572 metal/s and 28-95 constructors by
  10-16 min while KorgAI plateaued near 11 mex and ~20 builders); full-map extractor search radius
  (6000 -> 11000), uncapped early mex target and higher mex market priority; builder target cap
  64 -> 110 and raised per-type constructor caps (T1 48/T2 28/air 50/advAir 18), relaxed
  builder/army ratio, larger nano/adv-nano build-power targets; higher advanced-solar/converter
  caps and earlier fusion threshold; harder-to-kill builders with home-biased dodges and local
  response for raiders hitting far builders; higher Moho-upgrade priority; outer tower cap scales
  2-8 with extractors and income; scenario 112 strengthened for 20+ mex/far claim/builders; all
  117 pass; warning-clean.

- v0.6.43: economy/scaling pass: stronger role specialization + per-tick congestion spreading +
  incumbent job persistence in the builder market; spot-race expansion probability (enemy
  constructors/base distance), enemy-half risk, air-constructor far-site bonus and map-share
  pressure log; free-energy EMA with in-flight energy/converter accounting; bank-spill constructor
  demand; deeper rolling factory queues (up to 10) and same-tick def/role order ledger; scenario
  117 updated and scenario 118 added; all 118 pass; warning-clean.

- v0.6.44: army/defense/air/tech pass: remembered mobile enemy groups + arrival-time query;
  defense dispatch/tower anchors weight arrival time; fight ledger calibrated combat scale +
  per-def exposure/loss production factor; explicit squad state machine with squad fallback
  and join-window consistency; raid packs from surplus and remembered-defense danger; air
  wing massing hold/log and air memory; T2 value gate with front pressure/upgrade checks,
  extra T2 lab upgrade requirement, fusion threshold discount for upgrade backlog; scenario
  119 air-wing and extended 118 squad-state log; all 119 pass; warning-clean.

- v0.6.45: intel/late-game/diagnostics pass: remembered mobile groups decay into threat grid and
  strategy/counter-mix/eco/air profile, remembered economy raid targets, intel/unit-track log
  markers, high-ground LRPC candidate placement with log, cost-derived gantry carry threshold,
  scenario 120 enemy-mobile-memory; all 120 pass; warning-clean.

- v0.10.3: second CPU audit: eliminated repeated lowercase-string allocations and redundant Unit_getDef/Unit_getTeam callbacks with definition/unit caches; cached neutral units once per tick (removing per-pending getNeutralUnitsIn queries); cached nano-tower guard targets; enemy spatial grid for LRPC/nuke cluster scoring, raid danger, air AA route risk and builder safety; persistent formation terrain-check cache and duplicate open-ground probe removal; cached/reused land-corridor BFS; cached enemy water status; remote-only outer-threat scan; O(1) metal-spot heat lookup; 135 mock scenarios pass; warning-clean.
- v0.10.2: runtime CPU guardrails: hard 25 ms tick cap on placement/builder/pending/spot work, 12 ms soft target that automatically shrinks builder batches and placement budgets with a smoothed tick-time EMA, optional support stage deferral on overloaded ticks, fair rotating defer of remaining builders, and `cpu guard:` / `placeCap=` / `builderCap=` / `cpuGuard=` diagnostics; scenario 135 simulates slow callbacks and verifies guard engagement; 135 mock scenarios pass; warning-clean.
- v0.10.1: CPU/playability fix from the 8v8 log: shared per-tick extractor claim cache for building placement, bounded per-builder/per-tick placement candidate budgets with failure cooldowns, fewer T2/nano/defense/AA placement anchors/radii, cached feature scans and feature metadata, precomputed AA anchor coverage, rotated idle-builder batches, and `placeCells=` perf diagnostics; eliminates the 19-37 ms average / 220 ms max assign stalls; 134 mock scenarios pass; warning-clean.
- v0.10.0: implemented the BAR complete economy scaling and startup guide: phase-1 opening queue (2 mex, generator, 3rd mex + generator, lab, turrets, storage), constructor-first factory rhythm with raiders/resurrection bot and second constructor, single T1 lab supported by construction turrets, wind/solar early targets and storage buildings, T1 converter trap limit, phase-3 T2 metal-bank transition (reclaim T1 lab/spare solars/early converters; retire T1 lab so it never rebuilds; T2 constructor extraction upgrade with Commander/T1 assists), phase-4 fusion stepping stones, AFUS heavy build-power gate (20+ turrets / ~4000 BP) with advanced-converter pairing and spare-fusion reclaim, construction-turret ratio rule, heavy-project factory batch pause, and telemetry; 134 mock scenarios pass; warning-clean.
- v0.9.0: air/eco-targeting/counter-mix/intel bundle from the log and reference study: strike aircraft score visible and remembered static economy, nukes, anti-nukes, shields and long-range guns against target/route AA, skip cheap mobile raiders and support/resurrect bots, fall back to blind enemy-half metal spots, and hold at home when no target justifies the sortie; factory production multiplies role-portfolio scores by a pairwise per-metal square-law matchup value against enemy definitions seen recently; periodic recon trips to unobserved enemy-half metal spots when economy intel is stale; resurrection bots scavenge front wreck fields when nothing is resurrectable; new scout-recon telemetry; 130 mock scenarios pass; warning-clean.
- v0.8.0: economy harassment and army control from the loss log + reference study: economy-first raid goals over visible/remembered static structures with danger/value scoring, sticky targets and blind enemy-half metal-spot fallback; mobile support/resurrect bots no longer raid targets; raids continue while the main army holds under a decaying enemy field-army peak (bounded deadline, post-loss caution); losing squads regroup behind the nearest rearward own tower; nanite towers prefer actively producing factory queues; outer extractor tower coverage uses real weapon reach and scales with recent extractor losses; constructor target capped to 64 to preserve army production; new massing/retreat/blind-raid telemetry; 126 mock scenarios pass; warning-clean.
- v0.7.1: real 1v1 loss-log build-power/tech recovery: quota-limited direct core priorities with 1/3 market reserve, nano floors before extractor sprawl, T2 constructor rotation across adv power/fusion/adv nano/upgrade quota (no unconditional mex-upgrade preemption, T2 builders skip basic core jobs), actual T2 power switch plus basic emergency bridge, true-deficit-only energy command guard that never blocks power producers, local raids no longer block constructors or collapse queues, gradual T2+nano-gated factory scaling, rebalanced nano/mex targets, single air plant unless enemy air/high income, capped builder escorts; 123 mock scenarios pass; warning-clean.
- v0.7.0: radical economy/front/army rewrite: shortened bootstrap, no metal build budget, direct core build priorities, constructor/factory throughput scaling, builders preserve sites under local dodge, no factory queue clearing, front geometry from own/ally held ground + map centre/choke/ally-front anchors, forward staging/regroup at front, local-only raid response with real-attack full recall, earlier smaller attack waves, focus-fire fix, allied fortification clusters, status/front/ally-fortify logs; 123 mock scenarios pass; warning-clean.

- v0.6.57: security/bounds review: capped callback counts (unit defs/build options/metal spots), guarded optional cost/team callbacks, validated resource ids, fixed strict-weak-order sort comparators, NaN-safe ordering, bounded spatial-grid queries, clamped vision mip/map grid dimensions, safe map-coordinate clamping, spot-loss bounds check, coastal-defense AA/ground fallback classification, factory open-spot calculation, stale per-unit map pruning, 64-bit unit-id math; all 120 pass; warning-clean.

- v0.6.56: review bug fixes + doc cleanup: symmetric health-weighted squad assessment power, nearest focus-fallback target, single-order sent-ledger retirement and dead-factory cleanup, deduped enemy-economy intel with relative extractor upgrade classification, remembered-air excludes visible aircraft, air-plant log ordering, coastal-defense AA classification, fighter production bias; removed external names and environment paths from docs; corrected stale doc version headers; all 120 pass; warning-clean.

- v0.6.55: perf + cleanup: per-tick expansion spot-claim cache, permanent per-spot extractor buildability/land-reach memoization, perf diagnostics log; scenario 118 extended; all 120 pass; warning-clean; ASan/UBSan clean.

- v0.6.54: intel + scouting: information-value scout waypoint ranking, remembered enemy economy structures decay into strategy profile, unit-track avgHp; scenario checks preserved; all 120 pass; warning-clean.

- v0.6.53: air wing controller: air-plant valuation and rebuild priority, enemy-air-scaled fighter production, flight-route midpoint AA risk, wing state machine logging; scenario 118 extended; all 120 pass; warning-clean.

- v0.6.52: terrain-aware defense: asset-protection defense-share target under pressure, 16-ray buildable choke probe bonus on lane/attack anchors, defense-plan diagnostics; scenario 118 extended; all 120 pass; warning-clean.

- v0.6.51: squad assessment + focus dosing: local own/enemy power ratio and calibrated whole-squad fallback, focus-fire lethal-dose assignment with surplus secondary target, squad-assess diagnostics; scenario 118 extended; all 120 pass; warning-clean.

- v0.6.50: factory ledger + constructor floor: persistent cross-tick sent-order ledger with retirement, role/constructor accounting without double counting, upgrade-hand workload term, factory floor and queue diagnostics; scenario 118 extended; all 120 pass; warning-clean.

- v0.6.49: energy market + displaced stream: converter-floor/deficit energy price, energy-market diagnostics, displaced upgrade-stream charge on fusion/advanced fusion, derived T2 readiness log; scenario 118 extended; all 120 pass; warning-clean.

- v0.6.48: site registry + expansion ledger: central queueSite dedupe/adoption/contested lifecycle logs; road-heat path sampling, parallel enemy claim rate, remembered enemy builder pressure and low-income growth premium in spot scoring; expansion pick diagnostics; scenario 118 extended; all 120 pass; warning-clean.

- v0.6.47: cover/influence fields + predicted intel: own tower/radar cover field discounts effective threat for job risk; remembered mobile groups track velocity and extrapolate predicted arrival position; enemy-economy estimate and strategy diagnostics; air strike worth/expected-loss abort and squad avgHp log; scenario 118 extended; all 120 pass; warning-clean.

- v0.6.46: priced-job foundations + expansion ledger: shared job price terms (metal, energy
  opportunity, feed-stretched build time, wage time, lock-up/horizon discount, trip risk) with
  price-context log; per-spot heat/recent-loss/failed-build ledger and scoring; progress-aware
  helper crew caps, adoption/peel counters and expansion-ledger diagnostics; scenario 118
  extended; all 120 pass; warning-clean.

- ABI note: vendored Recoil headers remain pinned to engine tag `2026.09.03`.
