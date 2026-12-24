#!/usr/bin/env python3
"""Offline tuning helper for KorgAI infolog files.

Reads one or more BAR infolog.txt files, extracts KorgAI status/summary lines
and reports averages/peaks per team so thresholds can be tuned after games.
This is the offline half of the tuning loop; the AI emits structured status
and end-of-game summary lines suitable for this script.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from collections import defaultdict
from pathlib import Path


STATUS_RE = re.compile(r"KorgAI: team=(\d+) mex=(\d+) mex2=(\d+) energy=(\d+) advEnergy=(\d+) "
                       r"fusion=(\d+) conv=(\d+) factory=(\d+) advFactory=(\d+) gantry=(\d+) "
                       r"airFactory=(\d+) advAir=(\d+) naval=(\d+) ctor=(\d+) def=(\d+) "
                       r"radar=(\d+) jam=(\d+) aa=(\d+) nano=(\d+) anti=(\d+) nuke=(\d+) "
                       r"lrpc=(\d+) rez=(\d+) army=(\d+) raid=(\d+) enemyAir=(\d+) m=([\d.]+) "
                       r"mInc=([\d.]+) e=([\d.]+)/([\d.]+)\+([\d.]+).*mode=(\w+)")
SUMMARY_RE = re.compile(r"KorgAI: summary team=(\d+) frame=(\d+) buildOrders=(\d+) "
                        r"fightOrders=(\d+) units=(\d+) enemies=(\d+) home=\(([^)]*)\) "
                        r"diff=(\d+) aggr=(\d+)")

STATUS_FIELDS = [
    "mex", "mex2", "energy", "advEnergy", "fusion", "conv", "factory", "advFactory",
    "gantry", "airFactory", "advAir", "naval", "ctor", "def", "radar", "jam", "aa",
    "nano", "anti", "nuke", "lrpc", "rez", "army", "raid", "enemyAir",
]


def parse_file(path: Path) -> dict:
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
    })
    text = path.read_text(errors="replace")
    for line in text.splitlines():
        m = STATUS_RE.search(line)
        if m:
            team = int(m.group(1))
            st = stats[team]
            st["samples"] += 1
            for i, name in enumerate(STATUS_FIELDS):
                val = float(m.group(2 + i))
                st["last"][name] = val
                if val > st["peak"][name]:
                    st["peak"][name] = val
            m_inc = float(m.group(3 + len(STATUS_FIELDS)))
            e_cur = float(m.group(4 + len(STATUS_FIELDS)))
            e_inc = float(m.group(5 + len(STATUS_FIELDS)))
            e_use = float(m.group(6 + len(STATUS_FIELDS)))
            st["mInc_sum"] += m_inc
            if e_inc + e_use > 0.0:
                st["e_ratio_sum"] += e_cur / (e_inc + e_use)
                st["e_ratio_n"] += 1
            st["modes"][m.group(7 + len(STATUS_FIELDS))] += 1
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
                stats[int(team_match.group(1))]["defnames"].append(line.split("defnames", 1)[1].strip())
    return stats


def report(all_stats: dict, as_json: bool) -> int:
    if as_json:
        print(json.dumps({str(k): v for k, v in all_stats.items()}, indent=2))
        return 0
    total_teams = 0
    for path, stats in all_stats.items():
        print(f"== {path} ==")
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
                  f"fusion={peak['fusion']:.0f} factory={peak['factory']:.0f} "
                  f"advFactory={peak['advFactory']:.0f} gantry={peak['gantry']:.0f} "
                  f"air={peak['airFactory']:.0f} naval={peak['naval']:.0f} "
                  f"ctor={peak['ctor']:.0f} anti={peak['anti']:.0f} nuke={peak['nuke']:.0f} "
                  f"lrpc={peak['lrpc']:.0f} rez={peak['rez']:.0f} army={peak['army']:.0f}")
            if st["summary"]:
                su = st["summary"]
                print(f"    end f={su['frame']} build={su['buildOrders']} fight={su['fightOrders']} "
                      f"units={su['units']} enemies={su['enemies']} "
                      f"diff={su['difficulty']} aggr={su['aggression']}")
            if st["defnames"]:
                print(f"    defs: {st['defnames'][-1]}")
            # Basic tuning hints from the observed game.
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
        all_stats[str(p)] = parse_file(p)
    return report(all_stats, args.json)


if __name__ == "__main__":
    raise SystemExit(main())
