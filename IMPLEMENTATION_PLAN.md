# KorgAI implementation plan

Derived from observed match logs, public Recoil API constraints and high-level
design lessons learned from other strong BAR skirmish AIs. No external code is
copied and no external AI names are referenced in the shipped AI.

## P0 - Foundation

- [ ] Split the single source file into modules (catalog, placement, economy,
      production, defense, military, planner, logging) while keeping the
      public Recoil callback API only.
- [x] Expand DefInfo with cost, build time, build speed, energy conversion
      capacity/ratio, footprint and role data.
- [ ] Add spatial bucket grids for placement, coverage, radar and threat
      queries instead of repeated full unit/pending scans.
- [ ] Add decision trace lines and per-subsystem timing counters.
- [x] Key failed build sites by (defId, cell) rather than position alone.

## P1 - Economy and build power

- [x] Converter targets derived from actual energy surplus and per-converter
      conversion capacity instead of fixed counts.
- [x] Factory nano floors in reach: 2 for T1 lab, 4 for T2 lab, 9 for gantry,
      including plants still under construction.
- [x] Extra factories gated until existing factories have nano support.
- [x] T2 constructors prioritise extractor upgrades.
- [ ] Builder workload model: scale active constructors and concurrent sites
      from income, backlog and idle builders.
- [ ] Obsolete building reclaim after replacement (old power, T1 defenses,
      T1 construction turrets).
- [ ] Early fusion timing and multiple fusion scaling.
- [ ] Reclaim/resurrect wreck field with resurrection bots.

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
- [ ] Full footprint lattice with per-def stride, cluster cap (~16) and
      aisles derived from widest fielded hull; flush tiling metric.
- [ ] Terrain-aware path corridors and base anchor axis selection.

## P1 - Builder utility market

- [x] Replace role rotation with a compact scored-want builder election:
      job gain minus walk/time cost, mild role bias, feasibility checks.
- [ ] Spend categories: economy, build power, army, ground defense, air
      defense, sensing; derive from holdings and deficits.
- [ ] ETA ladder for economic growth vs T2/fusion/mex upgrades.
- [ ] Site crew limits: join existing site only when it shortens completion;
      scale simultaneous sites with income.
- [x] AA demand-driven: one cluster tower baseline, extra AA only after enemy
      air is seen (remaining: price by protected building value/risk).
- [ ] Radar/AA/defense coverage priced by protected building value and risk.

## P1 - Production and army composition

- [ ] Unit combat value from HP, DPS, range, area damage and role instead of
      metal cost alone.
- [ ] Role portfolio gaps answered from observed enemy composition (assault,
      riot, skirmisher, artillery, heavy, AA, air, support).
- [ ] Constructor production from backlog/income; phased reduction of cheap
      T1 combat output once T2 stands.
- [ ] Air/AA demand-driven production and counters.
- [ ] Body/lag cost penalty for very cheap large-count units.

## P1 - Army control

- [ ] One army owner; only squads issue combat orders.
- [ ] Squad states: forming, moving, engaged, falling back, regrouping.
- [ ] Formation ring slots instead of one waypoint; spread by unit role/size.
- [ ] Join window: late units wait for next wave instead of trickling in.
- [ ] Combat odds assessment before commit; whole-squad retreat when losing.
- [ ] Raid groups separate from main army; size from target defense.
- [ ] Focus fire, role standoff ranges, damage retreat thresholds.
- [ ] Terrain-reachability waypoint graph and stuck recovery.

## P2 - Air, water, strategic, team play

- [ ] Coordinated air wings: mass, strike economy/AA gaps, return/regroup.
- [ ] Water shipyard/defense/air response on relevant maps.
- [ ] Nuke salvo timing, anti-nuke coverage, LRPC battery focus, shields and
      jammers responding to fires.
- [ ] Public-callback ally coordination: avoid duplicate extractor claims,
      overlapping defenses/radar and share tech/army roles where observable.
- [ ] Counter-strategy profiles against strong economic/tech opponents.

## P2 - Performance and validation

- [ ] Spatial index and cached per-ownership-change summaries everywhere.
- [ ] Per-subsystem CPU timing and decision counters.
- [ ] Scenario tests for economy math, nano floors, clustering, T2 timing,
      defense/radar coverage, squad join/retreat and role composition.
- [ ] Keep warning-clean build, mock suite and ASan/UBSan clean for every
      packaged release.
