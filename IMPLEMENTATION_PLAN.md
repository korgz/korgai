# KorgAI implementation plan

Derived from observed match logs, public Recoil API constraints and high-level
design lessons learned from other strong BAR skirmish AIs. No external code is
copied and no external AI names are referenced in the shipped AI.

## P0 - Foundation

- [x] Split the single source file into modules (catalog, placement, economy,
      production, defense, military, planner, logging) while keeping the
      public Recoil callback API only.
- [x] Expand DefInfo with cost, build time, build speed, energy conversion
      capacity/ratio, footprint and role data.
- [x] Add spatial bucket grids for placement, coverage, radar and threat
      queries instead of repeated full unit/pending scans.
- [x] Add decision trace lines and per-subsystem timing counters.
- [x] Key failed build sites by (defId, cell) rather than position alone.

## P1 - Economy and build power

- [x] Converter targets derived from actual energy surplus and per-converter
      conversion capacity instead of fixed counts.
- [x] Factory nano floors in reach: 2 for T1 lab, 4 for T2 lab, 9 for gantry,
      including plants still under construction.
- [x] Extra factories gated until existing factories have nano support.
- [x] T2 constructors prioritise extractor upgrades.
- [x] Builder workload model: scale active constructors and concurrent sites
      from income, backlog, open spots and factory count.
- [x] Obsolete building reclaim after replacement (basic converters / old
      basic energy when advanced replacements stand).
- [x] Early fusion timing and multiple fusion scaling in the scored economy
      election and fusion target curve.
- [x] Reclaim/resurrect wreck field with resurrection bots (home + army field
      search centers, cooldown tracking).

## P1 - Placement lattice and clusters

- [x] Grid/block placement for grouped economy buildings (including advanced
      solar), defenses and radar anchored to existing structures instead of
      pure radial spreading; economy anchor uses cluster centroid.
- [x] Economy block: power generators packed together with converters and an
      AA tower inside the cluster.
- [x] Factory block: starter/T2 lab with turrets and AA close to the factory
      perimeter while preserving exit lanes.
- [x] One home radar; additional radar only for uncovered outer/extractor
      coverage with overlap protection (0.45 radar-radius overlap rule).
- [x] Full footprint lattice with per-def stride, cluster cap (~16), aisles
      derived from widest fielded hull, and flush/apart/isle tiling counters.
- [x] Terrain-aware path corridors and base anchor axis selection.

## P1 - Builder utility market

- [x] Replace role rotation with a compact scored-want builder election:
      job gain minus walk/time cost, mild role bias, feasibility checks.
- [x] Spend categories: economy, build power, army, ground defense, air
      defense, sensing; derive from holdings and deficits.
- [x] ETA ladder for economic growth vs T2/fusion/mex upgrades.
- [x] Site crew limits: per-cost worker caps, helper travel limits and
      income/backlog-scaled site concurrency.
- [x] AA demand-driven: one cluster tower baseline, extra AA only after enemy
      air is seen (remaining: price by protected building value/risk).
- [x] Radar/AA/defense coverage priced by protected building value and risk.

## P1 - Production and army composition

- [x] Unit combat value from HP, DPS, range, area damage and role (weapon
      callback stats with cost-based fallback).
- [x] Role portfolio gaps answered from observed enemy composition and
      target shares.
- [x] Constructor production from backlog/income; T1 lab switches to cheap
      fodder once a T2 land lab stands.
- [x] Air/AA demand-driven production and counters (air-seen AA response,
      air role mix, fighter share vs enemy air).
- [x] Body/lag cost penalty for cheap large-count units in per-metal value.

## P1 - Army control

- [x] One army owner (`runArmy`) with wave staging and committed-unit set.
- [x] Squad flow states implemented through gathering/wave staging, committed
      attack, falling back/regrouping cooldown and whole-wave retreat orders.
- [x] Formation ring slots for rally/target movement with role-based radii.
- [x] Join window: only units present at release join the committed wave;
      late units gather for the next wave.
- [x] Combat odds assessment before commit and whole-squad retreat/regroup
      cooldown when outmatched.
- [x] Raid groups separate from main army with target-based sizing and
      economic target selection.
- [x] Focus fire via attack-unit commands, formation spacing, role-based
      radii and damage retreat thresholds.
- [x] Land reachability grid for expansion, terrain-validated waypoints,
      threat detours and lateral stuck recovery.

## P2 - Air, water, strategic, team play

- [x] Coordinated air wings: mass, strike economy/AA gaps, return/regroup.
- [x] Water shipyard/coastal defense and dedicated naval combat-group targeting/patrol on relevant maps.
- [x] Nuke salvo timing, anti-nuke stockpile, LRPC battery focus, jammers and
      uncovered-value shield-network placement (front/economy/approach anchors).
- [x] Public-callback ally coordination: duplicate extractor races, allied
      nanoframe yields and placement keep-out around friendly/ally units.
- [x] Counter-strategy profiles against strong economic/tech opponents.

## P2 - Performance and validation

- [x] Spatial index and cached per-ownership-change summaries everywhere.
- [x] Per-subsystem CPU timing and decision counters.
- [x] Scenario tests for economy math, nano floors, clustering, T2 timing,
      defense/radar coverage, squad join/retreat and role composition.
- [x] Keep warning-clean build, mock suite and ASan/UBSan clean for every
      packaged release.
