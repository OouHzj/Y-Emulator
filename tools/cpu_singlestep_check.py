#!/usr/bin/env python3
"""
Optional External CPU SingleStepTests Verification Harness for Y-Emulator.

Checks whether an external SingleStepTests corpus directory (6502 / sm83 / z80 / arm7tdmi)
is present locally. When absent (e.g. on a fresh clone or standard CI runner), reports
SKIPPED honestly without inflating test counts, and prints instructions to obtain the
open-source test vectors from https://github.com/SingleStepTests.

Usage:
  python tools/cpu_singlestep_check.py [--corpus-dir <path>] [--win-exe build/hmds.exe] [--out report.md]
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

SUITES = [
    ("nes-6502", "65x02/nes6502/v1", "--nes-6502-exam"),
    ("gb-sm83", "sm83/v1", "--gb-sm83-exam"),
    ("z80", "z80/v1", "--z80-exam"),
    ("arm7tdmi", "arm7tdmi/v1", "--gba-arm-exam"),
]


def count_json_vectors(suite_dir: Path) -> tuple[int, int]:
    files = sorted(suite_dir.glob("*.json"))
    if not files:
        return 0, 0
    sample_cases = 0
    try:
        sample = json.loads(files[0].read_text(encoding="utf-8"))
        if isinstance(sample, list):
            sample_cases = len(sample)
    except Exception:
        sample_cases = 0
    return len(files), sample_cases * len(files)


def main() -> int:
    ap = argparse.ArgumentParser(description="Optional SingleStepTests external CPU accuracy checker")
    ap.add_argument("--corpus-dir", default="external/SingleStepTests", help="Root path containing SingleStepTests repos")
    ap.add_argument("--win-exe", default="", help="Optional hmds.exe path to invoke native CPU exam runners")
    ap.add_argument("--out", default="", help="Optional Markdown summary output file")
    args = ap.parse_args()

    root = Path(args.corpus_dir)
    rows = []
    any_found = False
    for name, rel, flag in SUITES:
        d = root / rel
        if not d.is_dir():
            rows.append((name, "SKIPPED", "0 files", f"Corpus missing ({d})"))
            continue
        n_files, est_cases = count_json_vectors(d)
        if n_files == 0:
            rows.append((name, "SKIPPED", "0 files", "Directory empty"))
            continue
        any_found = True
        if args.win_exe and Path(args.win_exe).is_file():
            cp = subprocess.run([args.win_exe, flag, str(d)], capture_output=True, text=True, check=False)
            status = "PASS" if cp.returncode == 0 else f"FAIL (rc={cp.returncode})"
            rows.append((name, status, f"{n_files} files (~{est_cases:,} vectors)", f"Executed {flag}"))
        else:
            rows.append((name, "FOUND (READY)", f"{n_files} files (~{est_cases:,} vectors)", "Pass --win-exe to execute"))

    lines = [
        "# SingleStepTests External CPU Verification Summary",
        "",
        "| Suite | Status | Corpus Size | Notes |",
        "| :--- | :--- | :--- | :--- |",
    ]
    for name, st, sz, note in rows:
        lines.append(f"| `{name}` | **{st}** | {sz} | {note} |")
    if not any_found:
        lines += [
            "",
            "> External SingleStepTests JSON vectors are not bundled in this repository (~1.5 GB).",
            "> To run them locally, clone desired suites from https://github.com/SingleStepTests into `external/SingleStepTests/`.",
        ]
    md = "\n".join(lines) + "\n"
    print(md)
    if args.out:
        Path(args.out).write_text(md, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
