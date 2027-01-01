#!/usr/bin/env python3
"""Offline tuning helper for KorgAI infolog files.

Reads BAR infolog.txt files, extracts KorgAI status/summary lines plus the
newer decision markers (opening plan, defence dispatch, air holds/aborts,
builder retreats, queue clears, lost structures, fight estimates, remembered
targets, T2 timing), and reports averages/peaks plus event counts.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path


STATUS_PREFIX = "KorgAI: team="
KV_RE = re.compile(r"(\w+)=([^\s]+)")
SUMMARY_RE = re.compile(r"KorgAI: summary team=(\d+) frame=(\d+) buildOrders=(\d+) "
                        r"fightOrders=(\d+) units=(\d+) enemies=(\d+) home=\(([^)]*)\) "
                        r"diff=(\d+) aggr=(\d+)")
BUILD_ORDER_RE = re.compile(r"KorgAI: build order #(\d+): (\S+)")
UNIT_ORDER_RE = re.compile(r"KorgAI: unit order #(\d+): (\S+)")
T2_ORDER_RE = re.compile(r"KorgAI: t2 plan: lab ordered at ([\d.]+)s")
T2_COMPLETE_RE = re.compile(r"KorgAI: t2 plan: lab complete at ([\d.]+)s")
PERF_TICK_RE = re.compile(r"KorgAI: perf tick avgMs=([\d.]+) maxMs=([\d.]+) samples=(\d+)")
PERF_SLICE_RE = re.compile(
    r"KorgAI: perf slice (?:avgMs )?(?:collectMs=([\d.]+) )?assignMs=([\d.]+) "
    r"facMs=([\d.]+) armyMs=([\d.]+) otherMs=([\d.]+)(?: totalMs=([\d.]+))? "
    r"(?:samples=\d+ )?(?:strategy|mode)=(\d+)(.*)")
METRICS_PREFIX = "KorgAI: metrics "

EVENT_MARKERS = {
    "opening_preempt": "KorgAI: opening preempted:",
    "defense_local": "KorgAI: defense dispatch: local",
    "defense_full": "KorgAI: defense dispatch: full",
    "air_hold": "KorgAI: air strike held:",
    "air_abort": "KorgAI: air strike aborted:",
    "builder_retreat": "KorgAI: builder retreat:",
    "factory_queue_clear": "KorgAI: factory queue: cleared constructor head",
    "structure_lost": "KorgAI: structure lost:",
    "fight_estimate": "KorgAI: fight estimate:",
    "scout_memory": "KorgAI: scout target: remembered",
    "scout_recon": "KorgAI: scout target: recon",
    "raid_memory": "KorgAI: raid target: remembered",
    "crew_join": "KorgAI: crew join:",
    "escort_assigned": "KorgAI: escort assigned:",
    "fight_ledger": "KorgAI: fight ledger:",
    "army_roles": "KorgAI: army roles:",
    "production_targets": "KorgAI: production targets:",
    "defense_lane": "KorgAI: defense lane:",
    "air_intercept": "KorgAI: air intercept:",
    "strategic_target": "KorgAI: strategic target: nuke",
    "shield_placement": "KorgAI: shield placement:",
    "defense_tier": "KorgAI: defense tier:",
    "ally_defense": "KorgAI: ally defense:",
    "naval_group": "KorgAI: naval group:",
    "antinuke_placement": "KorgAI: antinuke placement:",
    "air_retreat": "KorgAI: air retreat:",
    "resource_share": "KorgAI: resource share:",
    "raid_choice": "KorgAI: raid target: chose",
    "raid_blind": "KorgAI: raid target: blind",
    "massing": "KorgAI: massing:",
    "retreat": "KorgAI: retreat:",
    "mex_assist": "KorgAI: mex assist:",
    "batch_pause": "KorgAI: batch pause:",
    "air_target": "KorgAI: air target:",
    "coastal_defense": "KorgAI: coastal defense:",
    "lrpc_target": "KorgAI: lrpc target:",
    "repair_priority": "KorgAI: repair priority:",
    "strategic_defer": "KorgAI: strategic defer:",
    "nano_repair": "KorgAI: nano repair:",
    "field_reclaim": "KorgAI: field reclaim:",
    "resurrect_priority": "KorgAI: resurrect priority:",
    "antinuke_reserve": "KorgAI: antinuke reserve:",
    "naval_build": "KorgAI: naval build:",
    "air_build": "KorgAI: air build:",
    "obsolete_reclaim": "KorgAI: obsolete reclaim:",
    "outer_tower": "KorgAI: outer tower:",
    "mex_upgrade": "KorgAI: mex upgrade:",
    "opening_complete": "KorgAI: opening build sequence complete",
    "map_share": "KorgAI: map share:",
    "market": "KorgAI: market: picks=",
    "squad_state": "KorgAI: squad state:",
    "front": "KorgAI: front:",
    "status": "KorgAI: status:",
    "ally_fortify": "KorgAI: ally fortify:",
    "air_wing": "KorgAI: air wing:",
    "t2_value": "KorgAI: t2 value:",
    "intel_memory": "KorgAI: intel memory:",
    "unit_track": "KorgAI: unit track:",
    "lrpc_placement": "KorgAI: lrpc placement:",
    "build_calib": "KorgAI: build calib:",
    "price_context": "KorgAI: price context:",
    "expansion_ledger": "KorgAI: expansion ledger:",
    "fields": "KorgAI: fields:",
    "enemy_economy": "KorgAI: enemy economy:",
    "strategy": "KorgAI: strategy:",
    "site": "KorgAI: site:",
    "expansion": "KorgAI: expansion:",
    "energy_market": "KorgAI: energy market:",
    "factory_floor": "KorgAI: factory floor:",
    "factory_queue": "KorgAI: factory queue:",
    "squad_assess": "KorgAI: squad assess:",
    "defense_plan": "KorgAI: defense plan:",
    "air_plant_value": "KorgAI: air plant value:",
    "scout_pick": "KorgAI: scout pick:",
    "perf": "KorgAI: perf:",
}

STATUS_FIELDS = [
    "mex", "mex2", "energy", "advEnergy", "fusion", "advFusion", "conv",
    "factory", "advFactory", "gantry", "airFactory", "advAir", "naval", "ctor",
    "def", "radar", "jam", "aa", "nano", "anti", "nuke", "lrpc", "shield",
    "rez", "army", "raid", "enemyAir",
]


def parse_file(path: Path) -> tuple[dict, dict]:
    stats = defaultdict(lambda: {
        "samples": 0,
        "peak": defaultdict(float),
        "last": {},
        "modes": defaultdict(int),
        "mInc_sum": 0.0,
        "e_ratio_sum": 0.0,
        "e_ratio_n": 0,
        "summary": None,
        "defnames": [],
        "metrics": {},
    })
    events = {
        "counts": defaultdict(int),
        "build_orders": [],
        "unit_orders": [],
        "t2_order_s": [],
        "t2_complete_s": [],
        "enemy_memory": "",
        "perf": {
            "tick_samples": 0,
            "tick_weighted_ms": 0.0,
            "tick_max_ms": 0.0,
            "slice_n": 0,
            "collect_ms": 0.0,
            "assign_ms": 0.0,
            "fac_ms": 0.0,
            "army_ms": 0.0,
            "other_ms": 0.0,
            "total_ms": 0.0,
            "modes": defaultdict(int),
            "last_spend": "",
        },
    }
    text = path.read_text(errors="replace")
    for line in text.splitlines():
        if (STATUS_PREFIX in line and "mInc=" in line and "mode=" in line and
                "defnames" not in line):
            payload = line.split(STATUS_PREFIX, 1)[1]
            team_token, _, payload_rest = payload.partition(" ")
            pairs = dict(KV_RE.findall(payload_rest))
            if team_token.isdigit():
                team = int(team_token)
                st = stats[team]
                st["samples"] += 1
                for name in STATUS_FIELDS:
                    if name not in pairs:
                        continue
                    try:
                        val = float(pairs[name])
                    except ValueError:
                        continue
                    st["last"][name] = val
                    if val > st["peak"][name]:
                        st["peak"][name] = val
                try:
                    st["mInc_sum"] += float(pairs.get("mInc", 0.0))
                    m_cur = float(pairs.get("m", 0.0))
                    st["mCur_sum"] = st.get("mCur_sum", 0.0) + m_cur
                    e_parts = pairs.get("e", "0/0+0")
                    e_cur_s, rest = e_parts.split("/", 1) if "/" in e_parts else ("0", "0+0")
                    e_inc_s, e_use_s = rest.split("+", 1) if "+" in rest else (rest, "0")
                    e_cur, e_inc, e_use = float(e_cur_s), float(e_inc_s), float(e_use_s)
                    if e_inc + e_use > 0.0:
                        st["e_ratio_sum"] += e_cur / (e_inc + e_use)
                        st["e_ratio_n"] += 1
                    st["modes"][pairs.get("mode", "?")] += 1
                except (ValueError, IndexError):
                    pass
                continue
        s = SUMMARY_RE.search(line)
        if s:
            team = int(s.group(1))
            stats[team]["summary"] = {
                "frame": int(s.group(2)),
                "buildOrders": int(s.group(3)),
                "fightOrders": int(s.group(4)),
                "units": int(s.group(5)),
                "enemies": int(s.group(6)),
                "difficulty": int(s.group(8)),
                "aggression": int(s.group(9)),
            }
            continue
        if "KorgAI: team=" in line and "defnames" in line:
            team_match = re.search(r"team=(\d+) defnames", line)
            if team_match:
                stats[int(team_match.group(1))]["defnames"].append(
                    line.split("defnames", 1)[1].strip())
            continue
        bo = BUILD_ORDER_RE.search(line)
        if bo:
            events["counts"]["build_order"] += 1
            if len(events["build_orders"]) < 32:
                events["build_orders"].append(bo.group(2))
            continue
        uo = UNIT_ORDER_RE.search(line)
        if uo:
            events["counts"]["unit_order"] += 1
            if len(events["unit_orders"]) < 32:
                events["unit_orders"].append(uo.group(2))
            continue
        t2o = T2_ORDER_RE.search(line)
        if t2o:
            events["t2_order_s"].append(float(t2o.group(1)))
            continue
        t2c = T2_COMPLETE_RE.search(line)
        if t2c:
            events["t2_complete_s"].append(float(t2c.group(1)))
            continue
        if PERF_TICK_RE.search(line):
            pt = PERF_TICK_RE.search(line)
            avg_ms = float(pt.group(1))
            max_ms = float(pt.group(2))
            samples = int(pt.group(3))
            perf = events["perf"]
            perf["tick_samples"] += samples
            perf["tick_weighted_ms"] += avg_ms * samples
            perf["tick_max_ms"] = max(perf["tick_max_ms"], max_ms)
            continue
        if PERF_SLICE_RE.search(line):
            ps = PERF_SLICE_RE.search(line)
            perf = events["perf"]
            perf["slice_n"] += 1
            perf["collect_ms"] += float(ps.group(1) or 0.0)
            perf["assign_ms"] += float(ps.group(2))
            perf["fac_ms"] += float(ps.group(3))
            perf["army_ms"] += float(ps.group(4))
            perf["other_ms"] += float(ps.group(5))
            if ps.group(6):
                perf["total_ms"] += float(ps.group(6))
            perf["modes"][ps.group(7)] += 1
            tail = ps.group(8) or ""
            spend_match = re.search(r"spend=\S+", tail)
            if spend_match:
                perf["last_spend"] = spend_match.group(0)
            continue
        if METRICS_PREFIX in line:
            mt = re.search(r"team=(\d+)", line)
            if mt:
                mteam = int(mt.group(1))
                payload = line.split(METRICS_PREFIX, 1)[1]
                values = {}
                for key, val in re.findall(r"(\w+)=([^\s]+)", payload):
                    if key == "team":
                        continue
                    try:
                        values[key] = int(val) if re.fullmatch(r"-?\d+", val) else float(val)
                    except ValueError:
                        values[key] = val
                stats[mteam]["metrics"] = values
            events["counts"]["metrics"] += 1
            continue
        for name, marker in EVENT_MARKERS.items():
            if marker in line:
                events["counts"][name] += 1
                break
        if "KorgAI: enemy memory:" in line:
            events["counts"]["enemy_memory"] += 1
            events["enemy_memory"] = line.split("enemy memory:", 1)[1].strip()
    return stats, events


def report(all_stats: dict, as_json: bool) -> int:
    if as_json:
        print(json.dumps(all_stats, indent=2))
        return 0
    total_teams = 0
    for path, payload in all_stats.items():
        stats = payload["teams"]
        events = payload["events"]
        print(f"== {path} ==")
        counts = events["counts"]
        if counts:
            print("  events: " + " ".join(
                f"{k}={v}" for k, v in sorted(counts.items()) if k in EVENT_MARKERS or
                k in {"build_order", "unit_order", "enemy_memory"}))
        if events["build_orders"]:
            print("  first build orders: " + " ".join(events["build_orders"][:15]))
        if events["unit_orders"]:
            print("  first unit orders: " + " ".join(events["unit_orders"][:12]))
        if events["t2_order_s"]:
            print("  T2 ordered at: " + ", ".join(f"{v:.0f}s" for v in events["t2_order_s"][:4]))
        if events["t2_complete_s"]:
            print("  T2 complete at: " + ", ".join(f"{v:.0f}s" for v in events["t2_complete_s"][:4]))
        if events["enemy_memory"]:
            print("  last enemy memory: " + events["enemy_memory"])
        perf = events["perf"]
        if perf["tick_samples"]:
            avg_tick = perf["tick_weighted_ms"] / max(1, perf["tick_samples"])
            print(f"  perf tick: avgMs={avg_tick:.2f} maxMs={perf['tick_max_ms']:.2f} "
                  f"samples={perf['tick_samples']}")
        if perf["slice_n"]:
            n = perf["slice_n"]
            print(f"  perf slice avg: collect={perf['collect_ms']/n:.2f} "
                  f"assign={perf['assign_ms']/n:.2f} fac={perf['fac_ms']/n:.2f} "
                  f"army={perf['army_ms']/n:.2f} other={perf['other_ms']/n:.2f} "
                  f"total={perf['total_ms']/n:.2f} samples={n}"
                  + (f" lastSpend={perf['last_spend']}" if perf["last_spend"] else ""))
        for team in sorted(stats):
            st = stats[team]
            if not st["samples"] and not st["summary"]:
                continue
            total_teams += 1
            avg_inc = st["mInc_sum"] / max(1, st["samples"])
            e_ratio = (st["e_ratio_sum"] / st["e_ratio_n"]) if st["e_ratio_n"] else 0.0
            peak = st["peak"]
            print(f"  team {team}: samples={st['samples']} avg mInc={avg_inc:.1f} "
                  f"avg energy buffer/flow={e_ratio:.2f}")
            print(f"    peaks: mex={peak['mex']:.0f} moho={peak['mex2']:.0f} "
                  f"energy={peak['energy']:.0f} advEnergy={peak['advEnergy']:.0f} "
                  f"fusion={peak['fusion']:.0f} advFusion={peak['advFusion']:.0f} "
                  f"factory={peak['factory']:.0f} advFactory={peak['advFactory']:.0f} "
                  f"gantry={peak['gantry']:.0f} air={peak['airFactory']:.0f} "
                  f"naval={peak['naval']:.0f} ctor={peak['ctor']:.0f} "
                  f"shield={peak['shield']:.0f} anti={peak['anti']:.0f} "
                  f"nuke={peak['nuke']:.0f} lrpc={peak['lrpc']:.0f} "
                  f"rez={peak['rez']:.0f} army={peak['army']:.0f}")
            if st["summary"]:
                su = st["summary"]
                print(f"    end f={su['frame']} build={su['buildOrders']} fight={su['fightOrders']} "
                      f"units={su['units']} enemies={su['enemies']} "
                      f"diff={su['difficulty']} aggr={su['aggression']}")
            if st["metrics"]:
                m = st["metrics"]
                keys = ["ticks", "avgTickMs", "maxTickMs", "structureOrders",
                        "factoryOrders", "reclaimOrders", "repairOrders",
                        "guardOrders", "moveOrders", "stopOrders",
                        "stockpileOrders", "launchOrders", "losses",
                        "peakUnits", "peakCombat", "peakBuilders",
                        "peakEnemies", "peakEnemyAir"]
                parts = [f"{k}={m[k]}" for k in keys if k in m]
                if parts:
                    print("    metrics: " + " ".join(parts))
            if st["defnames"]:
                print(f"    defs: {st['defnames'][-1]}")
            hints = []
            if peak["advFactory"] >= 1 and peak["fusion"] < 1:
                hints.append("T2 exists but no fusion built: check T2 constructor count/income thresholds")
            if peak["advFactory"] >= 1 and peak["mex2"] < max(1.0, peak["mex"] * 0.35):
                hints.append("few Moho upgrades: check T2 constructor build power / upgrade retries")
            if peak["factory"] >= 2 and peak["ctor"] <= 1:
                hints.append("many factories but <=1 constructor: check constructor counting/build list")
            if peak["energy"] > 15 and peak["fusion"] < 1 and peak["advEnergy"] < 2:
                hints.append("basic energy spam: check energy target cap/income scale")
            if e_ratio < 0.25 and peak["conv"] >= 1:
                hints.append("low energy buffer: converters may be draining power")
            if hints:
                print("    hints:")
                for h in hints:
                    print(f"      - {h}")
    if total_teams == 0:
        print("No KorgAI status lines found.", file=sys.stderr)
        return 1
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("logs", nargs="+", type=Path)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()
    all_stats = {}
    for p in args.logs:
        teams, events = parse_file(p)
        all_stats[str(p)] = {
            "teams": {str(k): v for k, v in teams.items()},
            "events": {
                "counts": dict(events["counts"]),
                "build_orders": events["build_orders"],
                "unit_orders": events["unit_orders"],
                "t2_order_s": events["t2_order_s"],
                "t2_complete_s": events["t2_complete_s"],
                "enemy_memory": events["enemy_memory"],
                "perf": dict(events["perf"],
                             modes=dict(events["perf"]["modes"])),
            },
        }
    return report(all_stats, args.json)


if __name__ == "__main__":
    raise SystemExit(main())
