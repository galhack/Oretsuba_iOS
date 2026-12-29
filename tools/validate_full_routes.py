#!/usr/bin/env python3
"""Run the full route acceptance suite with real clicks.

The first five runs share one save directory: three Good Ends set
G[1], G[2] and G[3] in GAMEDATA.DAT, which unlocks the final True route's
"能够救赎" choice. Three extra runs use fresh profiles to verify the S04 bad
ending and both S01 early endings without inherited clear flags.
Player-owned game data is required and never copied.
"""
import argparse
import json
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HOST = ROOT / "build/host/playthrough"

PHASES = [
    {
        "id": "01-s02",
        "title": "S02 日和子 Good",
        "args": ["--policy", "first"],
        "visited": ["S00_00", "S01_01A", "S02_01A", "S03_01A", "S03C_01A", "S04_01A",
                    "S04_06J1", "S04_06K", "S02_10A", "SR_02", "S02_17A", "GAMERESET"],
        "globals": {"G1": 0, "G2": 1, "G3": 0, "G4": 0},
        "ui": {"S03_03B": (1, [False, True]), "S04_05I": (0, [True, False])},
    },
    {
        "id": "02-s03",
        "title": "S03 鸣 Good",
        "args": ["--choices", "0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,0"],
        "visited": ["S00_00", "S03_03B", "S03_03I", "S03_05C", "S04_06J1", "S03_16A",
                    "SR_03", "S03_23A", "GAMERESET"],
        "not_visited": ["SR_04", "S04_07A"],
        "globals": {"G1": 0, "G2": 1, "G3": 1, "G4": 0},
        "ui": {"S03_03B": (0, [True, True]), "S04_05I": (0, [True, False])},
    },
    {
        "id": "03-s01-asuka",
        "title": "S01 明日香 Good",
        "args": ["--choices", "1,1,0,1,1,0,0,1,0,1,1,0,0,0,0,0,0,0,0,0,0"],
        "visited": ["S01_05A", "S01_08C0", "S01_13B", "S01_14I", "S01_15B", "SR_00",
                    "S01_16A", "S01_19A", "S03_24", "GAMERESET"],
        "globals": {"G1": 1, "G2": 1, "G3": 1, "G4": 0, "G791": 4, "G792": 1,
                    "G795": 1, "G798": 0, "G800": 1},
        "ui": {"S03_03B": (1, [False, True]), "S04_05I": (0, [True, False])},
    },
    {
        "id": "04-s04-true",
        "title": "S04 真结局（跨周目解锁）",
        "args": ["--choices", "0,0,0,0,0,0,0,0,0,0,0,0,0,0,1"],
        "visited": ["S04_05I", "S04_06J2", "S04_07A", "S04_27A", "SR_04", "S04_28A",
                    "S04_28B", "S04_29A", "GAMERESET"],
        "not_visited": ["S04_06L"],
        "globals": {"G1": 1, "G2": 1, "G3": 1, "G4": 1, "G707": 1, "G708": 1, "G801": 1},
        "ui": {"S03_03B": (1, [False, True]), "S04_05I": (1, [True, True])},
    },
    {
        "id": "05-s01-kyou",
        "title": "S01 京 Good（第五个片尾）",
        # Encounter order is early S01 x5, S02 x7, S03 x1, S04 x2, then the
        # remaining optional S01 choices after S04_06K enters S01_05A.
        "args": ["--choices", "1,1,0,1,1,0,0,0,0,0,0,0,0,0,0,2,2,0,2,0,0"],
        "visited": ["S01_05A", "S01_08C0", "S01_10G1", "S01_14G", "S01_14G1", "S01_14H",
                    "S01_17A", "SR_01", "S01_18A", "S01_19A", "GAMERESET"],
        "globals": {"G1": 1, "G2": 1, "G3": 1, "G4": 1, "G791": 2, "G792": 2,
                    "G798": 1, "G799": 2, "G800": 1},
        "ui": {"S03_03B": (1, [False, True]), "S04_05I": (0, [True, True])},
    },
    {
        "id": "06-s04-bad",
        "title": "S04 Bad End：我们果然没有翅膀",
        "profile": "extra-bad-s04",
        "args": ["--choices", "0,0,0,0,0,0,0,0,0,0,1,0,1,1,0,0,0"],
        "visited": ["S02_06F", "S03_03B", "S03_03I", "S03_05C", "S04_05I", "S04_06J1",
                    "S04_06L", "GAMERESET", "TITLE"],
        "not_visited": ["S04_06K", "S01_05A", "S04_07A", "SR_00", "SR_01", "SR_02", "SR_03", "SR_04"],
        "globals": {"G1": 0, "G2": 0, "G3": 0, "G4": 0, "G681": 0, "G707": 1, "G708": 0,
                    "G709": 0, "G710": 1, "G791": 1, "G793": 2, "G794": 1, "G795": 0, "G796": 0,
                    "G797": 1,
                    "G801": 1, "G802": 1},
        "ui": {"S02_06F": (1, [True, True]), "S03_03B": (1, [True, True]),
               "S04_05I": (0, [True, False])},
    },
    {
        "id": "07-s01-bad-kyo",
        "title": "S01 提前收束 A：S01_14G2（京 flag 但同行不足）",
        "profile": "extra-bad-s01-kyo",
        "args": ["--choices", "1,1,0,1,1,0,0,0,0,0,0,0,0,0,0,2,2,0,2,1,1"],
        "visited": ["S01_05A", "S01_08C0", "S01_14G", "S01_14G2"],
        "not_visited": ["S01_14G1", "S01_14H", "S01_17A", "SR_01", "S01_18A", "S01_19A", "SR_00"],
        "globals": {"G1": 0, "G2": 0, "G3": 0, "G4": 0, "G470": 1, "G474": 0, "G787": 0,
                    "G681": 0, "G707": 1, "G708": 0, "G709": 1, "G710": 0, "G791": 2,
                    "G792": 2, "G795": 1, "G798": 1, "G799": 0, "G800": 1, "G801": 1},
        "ui": {"S03_03B": (1, [False, True]), "S04_05I": (0, [True, False]),
               "S01_12B": (1, [True, True]), "S01_13B": (1, [True, True])},
    },
    {
        "id": "08-s01-bad-asuka",
        "title": "S01 提前收束 B：S01_14J2（明日香线分数不足）",
        "profile": "extra-bad-s01-asuka",
        "args": ["--choices", "1,1,0,1,1,0,0,1,0,1,1,0,0,0,0,0,0,0,2"],
        "visited": ["S01_05A", "S01_08C0", "S01_14G", "S01_14I", "S01_14J2"],
        "not_visited": ["S01_14J1", "S01_14K", "S01_15B", "SR_00", "S01_16A", "S01_19A"],
        "globals": {"G1": 0, "G2": 0, "G3": 0, "G4": 0, "G474": 1, "G787": 2, "G470": 0,
                    "G681": 0, "G707": 1, "G708": 0, "G709": 1, "G710": 0, "G791": 3,
                    "G792": 1, "G795": 1, "G798": 0, "G799": 0, "G800": 1, "G801": 1},
        "ui": {"S03_03B": (1, [False, True]), "S04_05I": (0, [True, False]),
               "S01_09C0": (2, [True, True, True])},
    },
]


def evaluate(phase, report, log_text, returncode):
    """Check one report/log against the phase's acceptance contract."""
    errors = []
    if returncode != 0:
        errors.append(f"exit code {returncode}")
    expected_reason = phase.get("reason", "returned_to_title")
    if report.get("reason") != expected_reason:
        errors.append(f"reason: expected {expected_reason}, got {report.get('reason')}")
    if "unimplemented native" in log_text:
        errors.append("an unimplemented native was reached")
    warnings = [line for line in log_text.splitlines() if line.startswith("[warn]")]
    if warnings:
        errors.append("engine warning: " + "; ".join(warnings))
    visited = set(report.get("visited_scripts", []))
    for name in phase.get("visited", []):
        if name not in visited:
            errors.append(f"missing visited script {name}")
    for name in phase.get("not_visited", []):
        if name in visited:
            errors.append(f"unexpected visited script {name}")
    actual_globals = report.get("final_globals", {})
    for key, value in phase.get("globals", {}).items():
        if actual_globals.get(key) != value:
            errors.append(f"{key}: expected {value}, got {actual_globals.get(key)}")
    by_script = {}
    for choice in report.get("choices", []):
        by_script.setdefault(choice["script"], []).append(choice)
    for script, (selected, enabled) in phase.get("ui", {}).items():
        found = by_script.get(script, [])
        if not found:
            errors.append(f"no choice recorded for {script}")
            continue
        choice = found[-1]
        if choice["selected"] != selected:
            errors.append(f"{script}: expected selected={selected}, got {choice['selected']}")
        actual_enabled = [item["enabled"] for item in choice["options"]]
        if actual_enabled != enabled:
            errors.append(f"{script}: expected enabled={enabled}, got {actual_enabled}")
        for option in choice["options"]:
            if not option["enabled"] and choice["options"][choice["selected"]] is option:
                errors.append(f"{script}: selected a disabled option")
    return {
        "id": phase["id"],
        "title": phase["title"],
        "ok": not errors,
        "errors": errors,
        "seconds": None,
        "frames": report.get("frames"),
        "messages": report.get("messages"),
        "choices_made": report.get("choices_made"),
        "visited_scripts": len(visited),
        "peak_rss_bytes": report.get("peak_rss_bytes"),
        "final_globals": actual_globals,
        "warnings": warnings,
        "report": "",
        "log": None,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("patch", type=Path)
    parser.add_argument("--out", type=Path, default=ROOT / "build/validation/full-routes")
    parser.add_argument("--click-interval", type=int, default=3)
    parser.add_argument("--start", type=int, default=1)
    parser.add_argument("--end", type=int, default=len(PHASES))
    parser.add_argument("--fresh", action="store_true", help="remove the output directory first")
    parser.add_argument("--collect", action="store_true", help="re-evaluate existing reports without running the game")
    args = parser.parse_args()
    out = args.out.resolve()
    if args.fresh and out.exists():
        if ROOT not in out.parents:
            raise SystemExit(f"refusing to remove output outside repository: {out}")
        shutil.rmtree(out)
    reports = out / "reports"
    reports.mkdir(parents=True, exist_ok=True)
    existing_phases = {}
    previous_summary = out / "summary.json"
    if not args.fresh and previous_summary.is_file():
        try:
            existing_phases = {entry["id"]: entry for entry in json.loads(previous_summary.read_text())["phases"]}
        except (ValueError, KeyError):
            existing_phases = {}
    summary = {"out": str(out), "click_interval": args.click_interval, "phases": [], "ok": True}
    if args.collect:
        for phase in PHASES:
            report_path = reports / f"{phase['id']}.json"
            log_path = out / f"{phase['id']}.log"
            if not report_path.is_file() or not log_path.is_file():
                continue
            report = json.loads(report_path.read_text())
            log_text = log_path.read_text(errors="replace")
            entry = evaluate(phase, report, log_text, 0 if report.get("ok") and "PASS:" in log_text else 1)
            entry["report"] = str(report_path)
            entry["log"] = str(log_path)
            existing_phases[phase["id"]] = entry
        summary["phases"] = [existing_phases[p["id"]] for p in PHASES if p["id"] in existing_phases]
        summary["ok"] = len(summary["phases"]) == len(PHASES) and all(p["ok"] for p in summary["phases"])
        (out / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n")
        for entry in summary["phases"]:
            print(f"{entry['id']}: {'PASS' if entry['ok'] else 'FAIL'} {entry['errors']}")
        print(f"COLLECTED: {'PASS' if summary['ok'] else 'FAIL'} ({len(summary['phases'])}/{len(PHASES)} phases)")
        return 0 if summary["ok"] else 1
    for index, phase in enumerate(PHASES, 1):
        if index < args.start or index > args.end:
            continue
        report_path = reports / f"{phase['id']}.json"
        log_path = out / f"{phase['id']}.log"
        profile = out / ("profile" if not phase.get("profile") else f"profile-{phase['profile']}")
        profile.mkdir(parents=True, exist_ok=True)
        command = [str(HOST), str(args.data.resolve()), str(args.patch.resolve()), "--chs",
                   "--click-interval", str(args.click_interval), "--max-frames", "1000000",
                   "--progress", "100000", "--save", str(profile), "--report", str(report_path), "--shots",
                   str(out / "shots" / phase["id"])] + phase["args"]
        print(f"[{index}/{len(PHASES)}] {phase['title']} ...", flush=True)
        started = time.monotonic()
        result = subprocess.run(command, capture_output=True, text=True, timeout=1800)
        elapsed = time.monotonic() - started
        log_path.write_text(result.stdout + result.stderr)
        report = json.loads(report_path.read_text()) if report_path.is_file() else {}
        entry = evaluate(phase, report, result.stderr, result.returncode)
        entry["seconds"] = round(elapsed, 2)
        entry["report"] = str(report_path)
        entry["log"] = str(log_path)
        errors = entry["errors"]
        existing_phases[phase["id"]] = entry
        summary["phases"] = [existing_phases[p["id"]] for p in PHASES if p["id"] in existing_phases]
        summary["ok"] = all(p["ok"] for p in summary["phases"])
        print(f"    {'PASS' if entry['ok'] else 'FAIL'} frames={entry['frames']} messages={entry['messages']} "
              f"choices={entry['choices_made']} time={elapsed:.1f}s globals={entry['final_globals']}", flush=True)
        for error in errors:
            print(f"    ! {error}", flush=True)
        (out / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n")
    (out / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n")
    print(f"RESULT: {'PASS' if summary['ok'] else 'FAIL'} ({len(summary['phases'])} phases) -> {out / 'summary.json'}")
    return 0 if summary["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
