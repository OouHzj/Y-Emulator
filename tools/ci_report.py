#!/usr/bin/env python3
"""
Reproducible clean-clone test report generator for Y-Emulator.

Runs all tests that can be executed strictly from a clean git clone (no
commercial ROMs, no external CPU corpora, no proprietary BIOS) and emits a
transparent Markdown / JSON report that clearly separates:
  - PASS    : executed and verified in this environment
  - FAIL    : executed and failed (causes non-zero exit code)
  - SKIPPED : requires platform-specific binary or external test corpus
  - NOT-RUN : requires physical hardware or user-owned ROMs not in the repo
"""

from __future__ import annotations

import argparse
import datetime
import json
import os
import platform
import re
import subprocess
import sys
import time
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import List, Optional, Tuple


ROOT = Path(__file__).resolve().parent.parent


@dataclass
class CheckResult:
    suite: str
    category: str
    status: str  # PASS | FAIL | SKIPPED | NOT-RUN
    details: str
    duration_s: float = 0.0


# Bundled open-source fixture ROMs authored in-repo (samples/ and gba/).
# Each entry lists (core, rom_path, frames, expected_hashes_per_screen, require_non_black_screen_idx).
# Note: passing a deterministic smoke fixture proves core boot, frame execution,
# and reproducible output on that minimal fixture; it does NOT imply broad
# commercial game compatibility.
BUNDLED_FIXTURES: List[Tuple[str, str, int, Tuple[str, ...], int]] = [
    ("nds", "samples/nds-2d.nds", 20, ("B1C3695B6C660383", "F8A625B558C62943"), 1),
    ("nds", "samples/nds-2d-layers.nds", 20, ("B1C3695B6C660383", "592CAB30A4760383"), 1),
    ("nds", "samples/nds-2d-obj.nds", 20, ("B1C3695B6C660383", "19CFC98D44894183"), 1),
    ("gba", "gba/hmds-demo.gba", 20, ("7959A8F99A225933",), 0),
    ("gb", "gba/hmds-gbtest.gb", 20, ("37912181D6B3959B",), 0),
    ("nes", "gba/hmds-nesdemo.nes", 20, ("E98CE43C1F7AEDFA",), 0),
    ("md", "gba/hmds-mddemo.bin", 60, ("6D442A2B4DC87283",), 0),
    ("sfc", "gba/hmds-sfcdemo.bin", 20, ("C9D2AB2D593C0383",), 0),
    ("pce", "gba/hmds-pcedemo.bin", 20, ("199A32FE4076E9E3",), 0),
    ("wsc", "gba/hmds-wscdemo.wsc", 20, ("BCF19EF435B8E703",), 0),
    ("sms", "gba/hmds-sms-draw.sms", 20, ("CF96341F2E52EB83",), 0),
    ("msx", "gba/hmds-msx-gfx.msx", 20, ("F7A983995FBB92B1",), 0),
    ("zx", "gba/hmds-zx-mc.rom", 20, ("2557CACE79458383",), 0),
    ("dos", "gba/hmds-dosdemo.com", 20, ("B59CAA90118F3003",), 0),
    ("n64", "gba/hmds-n64demo.n64", 20, ("44E578596892C9E7",), 0),
    ("ss", "samples/ss-demo.bin", 20, ("CF70D6A3267F7883",), 0),
    ("cps1", "samples/cps1-demo.bin", 20, ("71066DE201D40383",), 0),
    ("cps2", "samples/cps2-demo.bin", 20, ("FD8EAAF06F9F1AC3",), 0),
    ("neogeo", "samples/neogeo-demo.p1", 20, ("8F142C338AA8EFD3",), 0),
    ("ngp", "samples/ngp-demo.ngc", 20, ("B92AA9479C1B0D1B",), 0),
    ("vb", "samples/vb-demo.vb", 20, ("B933429EC0BEB083",), 0),
    ("psp", "samples/psp-demo.pbp", 20, ("0B30A546A5887AB4",), 0),
]


def run_cmd(cmd: List[str], cwd: Path = ROOT, timeout: int = 120, merge_stderr: bool = True) -> Tuple[int, str, float]:
    t0 = time.monotonic()
    proc = subprocess.run(
        cmd,
        cwd=str(cwd),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT if merge_stderr else subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=timeout,
    )
    return proc.returncode, proc.stdout, time.monotonic() - t0


def find_exe(base_dir: Path, name: str) -> Optional[Path]:
    candidates = [
        base_dir / (name + ".exe"),
        base_dir / name,
        base_dir / "Release" / (name + ".exe"),
        base_dir / "Release" / name,
    ]
    for p in candidates:
        if p.is_file():
            return p
    return None


def git_revision() -> str:
    try:
        rc, out, _ = run_cmd(["git", "rev-parse", "--short", "HEAD"])
        if rc == 0:
            return out.strip()
    except Exception:
        pass
    return "unknown"


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate reproducible clean-clone test report.")
    ap.add_argument("--cmake-dir", default="build-cli", help="CMake build directory containing ycore-cli and ycore-safety-test")
    ap.add_argument("--win-exe", default="build/hmds.exe", help="Path to Win64 hmds.exe (optional)")
    ap.add_argument("--out", default="", help="Write Markdown report to this file path")
    ap.add_argument("--json", default="", help="Write JSON report to this file path")
    args = ap.parse_args()

    cmake_dir = (ROOT / args.cmake_dir).resolve() if not Path(args.cmake_dir).is_absolute() else Path(args.cmake_dir)
    win_exe = (ROOT / args.win_exe).resolve() if not Path(args.win_exe).is_absolute() else Path(args.win_exe)

    results: List[CheckResult] = []

    # 1. Cross-platform CMake CLI & safety checks
    cli_bin = find_exe(cmake_dir, "ycore-cli")
    safety_bin = find_exe(cmake_dir, "ycore-safety-test")

    if cli_bin:
        rc, out, dt = run_cmd([str(cli_bin), "--selftest"])
        results.append(CheckResult(
            suite="ycore-cli --selftest",
            category="Clean-Clone Core",
            status="PASS" if rc == 0 else "FAIL",
            details=out.strip().splitlines()[-1] if out.strip() else f"exit={rc}",
            duration_s=dt,
        ))
    else:
        results.append(CheckResult(
            suite="ycore-cli --selftest",
            category="Clean-Clone Core",
            status="SKIPPED",
            details=f"ycore-cli not built in {cmake_dir.name}",
        ))

    if safety_bin:
        rc, out, dt = run_cmd([str(safety_bin)])
        summary_line = out.strip().splitlines()[-1] if out.strip() else f"exit={rc}"
        results.append(CheckResult(
            suite="ycore-safety-test (malformed ROMs / archives / saves / DOS sandbox)",
            category="Memory & Sandbox Safety",
            status="PASS" if rc == 0 else "FAIL",
            details=summary_line,
            duration_s=dt,
        ))
    else:
        results.append(CheckResult(
            suite="ycore-safety-test (malformed ROMs / archives / saves / DOS sandbox)",
            category="Memory & Sandbox Safety",
            status="SKIPPED",
            details=f"ycore-safety-test not built in {cmake_dir.name}",
        ))

    # 2. Bundled open-source sample fixture deterministic checks (all screens verified)
    if cli_bin:
        fixture_pass = 0
        fixture_fail: List[str] = []
        fixture_dt = 0.0
        for core, rel_rom, frames, expected_hashes, req_non_black in BUNDLED_FIXTURES:
            rom_path = ROOT / rel_rom
            if not rom_path.is_file():
                fixture_fail.append(f"{core}({rel_rom}): missing")
                continue
            rc, out, dt = run_cmd(
                [str(cli_bin), "--core", core, "--rom", str(rom_path), "--frames", str(frames), "--hash", "--json"],
                merge_stderr=False,
            )
            fixture_dt += dt
            try:
                payload = json.loads(out.strip()) if rc == 0 else {}
            except Exception as exc:
                fixture_fail.append(f"{core}({rel_rom}): invalid json ({exc})")
                continue
            screens = payload.get("screens", [])
            got_hashes = tuple(str(s.get("hash", "")).upper() for s in screens)
            non_black_ok = (
                req_non_black < 0
                or (req_non_black < len(screens) and int(screens[req_non_black].get("non_black", 0)) > 0)
            )
            if rc == 0 and got_hashes == expected_hashes and non_black_ok:
                fixture_pass += 1
            else:
                fixture_fail.append(
                    f"{core}({Path(rel_rom).name}): rc={rc} got={got_hashes} want={expected_hashes} nb_ok={non_black_ok}"
                )
        results.append(CheckResult(
            suite=f"Bundled open-source fixtures ({len(BUNDLED_FIXTURES)} ROMs / 17 cores, all-screen hash)",
            category="Clean-Clone Fixtures",
            status="PASS" if not fixture_fail else "FAIL",
            details=(
                f"{fixture_pass}/{len(BUNDLED_FIXTURES)} exact all-screen hash matches (NDS Top+Bottom verified)"
                if not fixture_fail else "; ".join(fixture_fail[:5])
            ),
            duration_s=fixture_dt,
        ))

        nds_sample_script = ROOT / "tools" / "check_nds_2d_sample.py"
        if nds_sample_script.is_file():
            rc_n, out_n, dt_n = run_cmd([sys.executable, str(nds_sample_script), "--cmake-dir", str(cmake_dir)])
            last_n = out_n.strip().splitlines()[-1] if out_n.strip() else f"exit={rc_n}"
            results.append(CheckResult(
                suite="tools/check_nds_2d_sample.py (NDS dual-screen pixels & KEYINPUT response)",
                category="Clean-Clone Fixtures",
                status="PASS" if rc_n == 0 else "FAIL",
                details=last_n,
                duration_s=dt_n,
            ))
    else:
        results.append(CheckResult(
            suite=f"Bundled open-source fixtures ({len(BUNDLED_FIXTURES)} ROMs / 17 cores)",
            category="Clean-Clone Fixtures",
            status="SKIPPED",
            details=f"ycore-cli not built in {cmake_dir.name}",
        ))

    # 3. Windows desktop build checks (when hmds.exe is available)
    if platform.system() == "Windows" and win_exe.is_file():
        rc, out, dt = run_cmd([str(win_exe), "--selfcheck"])
        m_total = re.search(r"自检结论:\s*PASS\s*(\d+)\s*/\s*FAIL\s*(\d+)", out)
        per_pass = sum(int(x) for x in re.findall(r"考卷:\s*PASS\s*(\d+)\s*/\s*FAIL\s*0", out))
        detail = (
            f"{m_total.group(1)} suites / {per_pass} assertions passed, {m_total.group(2)} failed"
            if m_total else f"exit={rc}"
        )
        if rc != 0:
            fail_lines = [ln.strip() for ln in out.splitlines() if "[失败]" in ln or "FAIL" in ln]
            if fail_lines:
                print("hmds.exe --selfcheck failures:", file=sys.stderr)
                for fl in fail_lines[:20]:
                    print("  ", fl, file=sys.stderr)
        results.append(CheckResult(
            suite="hmds.exe --selfcheck (14 built-in ROM-free suites)",
            category="Windows Desktop",
            status="PASS" if rc == 0 else "FAIL",
            details=detail,
            duration_s=dt,
        ))

        nds_hd_script = ROOT / "tools" / "nds_hd_check.py"
        if nds_hd_script.is_file():
            rc2, out2, dt2 = run_cmd([sys.executable, str(nds_hd_script)])
            pass_lines = [ln for ln in out2.splitlines() if ln.startswith("PASS ")]
            results.append(CheckResult(
                suite="tools/nds_hd_check.py (NDS HD 2.0 pixel & atlas parity)",
                category="Windows Desktop",
                status="PASS" if rc2 == 0 else "FAIL",
                details=f"{len(pass_lines)}/6 checks passed" if rc2 == 0 else f"exit={rc2}",
                duration_s=dt2,
            ))
    else:
        reason = (
            "Windows-only desktop target (skipped on non-Windows host)"
            if platform.system() != "Windows"
            else f"{args.win_exe} not built in this run"
        )
        results.append(CheckResult(
            suite="hmds.exe --selfcheck (14 built-in ROM-free suites)",
            category="Windows Desktop",
            status="SKIPPED",
            details=reason,
        ))
        results.append(CheckResult(
            suite="tools/nds_hd_check.py (NDS HD 2.0 pixel & atlas parity)",
            category="Windows Desktop",
            status="SKIPPED",
            details=reason,
        ))

    # 4. External-corpus & hardware-dependent suites (explicitly reported as SKIPPED / NOT-RUN)
    results.extend([
        CheckResult(
            suite="SNES 65816 external CPU vector suite (TomHarte ProcessorTests)",
            category="External Corpus",
            status="SKIPPED",
            details="External test corpus (~1.49M JSON vectors) is not bundled in this repository",
        ),
        CheckResult(
            suite="SNES SPC700 external CPU vector suite",
            category="External Corpus",
            status="SKIPPED",
            details="External test corpus (3,000 vectors) is not bundled in this repository",
        ),
        CheckResult(
            suite="Android APK build & real-device 60 Hz frame-timing benchmark",
            category="Mobile Hardware",
            status="NOT-RUN",
            details="Requires Android SDK/NDK and a physical ARM64 device attached via ADB",
        ),
        CheckResult(
            suite="Commercial ROM boot / compatibility / save-state double-blind tests",
            category="Commercial ROMs",
            status="NOT-RUN",
            details="Commercial ROMs are not distributed in this repository; verify locally with legally owned dumps",
        ),
    ])

    counts = {k: sum(1 for r in results if r.status == k) for k in ("PASS", "FAIL", "SKIPPED", "NOT-RUN")}
    now_utc = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC")
    rev = git_revision()

    lines = [
        "# Y-Emulator Automated Verification Report",
        "",
        f"- **Generated**: `{now_utc}`",
        f"- **Git Commit**: `{rev}`",
        f"- **Host OS**: `{platform.system()} {platform.release()} ({platform.machine()})`",
        f"- **Python**: `{platform.python_version()}`",
        f"- **Summary**: **{counts['PASS']} PASS** · **{counts['FAIL']} FAIL** · **{counts['SKIPPED']} SKIPPED** · **{counts['NOT-RUN']} NOT-RUN**",
        "",
        "> **Scope Note**: Clean-clone CI verifies compilation, memory/sandbox boundary safety, built-in ROM-free unit suites, and deterministic execution on minimal open-source fixtures included in this repository. Passing minimal fixtures does **not** claim broad commercial game compatibility; external CPU corpora and hardware/commercial tests are listed separately below as `SKIPPED` or `NOT-RUN`.",
        "",
        "| Suite | Category | Status | Details | Duration |",
        "| :--- | :--- | :---: | :--- | ---: |",
    ]
    badge = {"PASS": "PASS", "FAIL": "FAIL", "SKIPPED": "SKIPPED", "NOT-RUN": "NOT-RUN"}
    for r in results:
        dur = f"{r.duration_s:.2f}s" if r.duration_s > 0 else "-"
        lines.append(f"| {r.suite} | {r.category} | **{badge[r.status]}** | {r.details} | {dur} |")

    md = "\n".join(lines) + "\n"
    if args.out:
        out_p = Path(args.out)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text(md, encoding="utf-8")
    else:
        print(md)

    if args.json:
        jp = Path(args.json)
        jp.parent.mkdir(parents=True, exist_ok=True)
        jp.write_text(
            json.dumps(
                {
                    "generated_utc": now_utc,
                    "commit": rev,
                    "host": f"{platform.system()} {platform.release()} ({platform.machine()})",
                    "counts": counts,
                    "results": [asdict(r) for r in results],
                },
                indent=2,
                ensure_ascii=False,
            ) + "\n",
            encoding="utf-8",
        )

    return 1 if counts["FAIL"] > 0 else 0


if __name__ == "__main__":
    raise SystemExit(main())
