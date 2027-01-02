"""Regenerate the NDS 2D samples and exercise both CLI and desktop ROM entry paths."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_nds_2d_frame import check_frame

# Tracked open-source fixture baselines (regenerated deterministically by tools/mk_nds_2d_sample.py).
BASELINES = {
    "ROM SHA-256": "571a5279050950b80ff0ccf72da37d98877e4c5e1581445b43400400f526141d",
    "INPUT SHA-256": "b0a11fb9e2ffd3c537ff66d4938b582dd3d49cee4e230234761cb190db7c1b20",
    "TOP": "B1C3695B6C660383",
    "BOT": "F8A625B558C62943",
    "BOT_PRESSED": "115D4869CC0B3943",
}


def find_cli(root: Path, cmake_dir: str) -> Path | None:
    search_dirs = []
    if cmake_dir:
        p = Path(cmake_dir)
        search_dirs.append(p if p.is_absolute() else (root / p))
    else:
        for name in ("build-cli", "build-cmake", "build"):
            search_dirs.append(root / name)
    for d in search_dirs:
        for cand in (d / "ycore-cli.exe", d / "ycore-cli", d / "Release" / "ycore-cli.exe", d / "Release" / "ycore-cli"):
            if cand.is_file():
                return cand
    return None


def regenerate(root, work, name, expected_sha, *options):
    generated = work / name
    subprocess.run([sys.executable, root / "tools" / "mk_nds_2d_sample.py", *options, generated],
                   check=True, capture_output=True, timeout=30)
    data = generated.read_bytes()
    if data != (root / "samples" / name).read_bytes() or hashlib.sha256(data).hexdigest() != expected_sha:
        raise ValueError(f"{name}: generator, tracked ROM or baseline SHA-256 differs")
    return generated


def desktop_frame(exe, rom, name, frames, tile_x, *options):
    output = rom.parent / f"{name}.bmp"
    subprocess.run([exe, rom.name, "--test", str(frames), *options, "--shot", output.name],
                   cwd=rom.parent, check=True, capture_output=True, timeout=30)
    check_frame(output.read_bytes(), tile_x=tile_x)


def cli_frame(cli, rom, name, frames, tile_x, expected_bot_hash, *options):
    output = rom.parent / f"{name}.bmp"
    proc = subprocess.run(
        [str(cli), "--core", "nds", "--rom", str(rom), "--frames", str(frames),
         "--hash", "--json", "--shot", str(output), *options],
        cwd=rom.parent, check=True, capture_output=True, timeout=30, text=True, encoding="utf-8", errors="replace",
    )
    payload = json.loads(proc.stdout.strip())
    screens = payload.get("screens", [])
    if len(screens) != 2:
        raise ValueError(f"{name}: expected 2 screens in ycore-cli --json, got {len(screens)}")
    if screens[0].get("hash") != BASELINES["TOP"] or screens[1].get("hash") != expected_bot_hash:
        raise ValueError(f"{name}: CLI dual-screen hash mismatch: {screens}")
    if screens[1].get("non_black", 0) <= 0:
        raise ValueError(f"{name}: Screen 1 unexpectedly all-black")
    check_frame(output.read_bytes(), tile_x=tile_x)


def verify(root, cmake_dir: str = ""):
    exe = root / "build" / "hmds.exe"
    cli = find_cli(root, cmake_dir)
    if not exe.is_file() and not cli:
        raise ValueError("neither build/hmds.exe nor ycore-cli was found")

    tmp_parent = root / "build" if (root / "build").is_dir() else root
    checked = []
    with tempfile.TemporaryDirectory(dir=tmp_parent, prefix="nds-2d-") as tmp:
        work = Path(tmp)
        generated = regenerate(root, work, "nds-2d.nds", BASELINES["ROM SHA-256"])
        interactive = regenerate(root, work, "nds-2d-input.nds", BASELINES["INPUT SHA-256"], "--interactive")

        if cli:
            cli_frame(cli, generated, "cli-static", 3, 0, BASELINES["BOT"])
            cli_frame(cli, interactive, "cli-idle", 5, 0, BASELINES["BOT"])
            cli_frame(cli, interactive, "cli-pressed", 5, 128, BASELINES["BOT_PRESSED"],
                      "--key-at", "1:1", "--key-at", "3:0")
            checked.append("ycore-cli(dual-screen+input)")

        if exe.is_file():
            desktop_frame(exe, generated, "desktop", 3, 0)
            play = subprocess.run([exe, "--play", generated.name, "--play-frames", "3",
                                   "--play-hash", "--play-shot", "play.bmp"],
                                  cwd=work, check=True, capture_output=True, timeout=30)
            check_frame((work / "play.bmp").read_bytes())
            hashes = re.findall(r"^播放屏幕哈希 nds 屏(\d+) ([0-9A-F]{16})\s*$",
                                play.stdout.decode("utf-8"), re.M)
            if hashes != [("0", BASELINES["TOP"]), ("1", BASELINES["BOT"])]:
                raise ValueError(f"screen hash mismatch: {hashes}")

            # KEYINPUT is active low. Each tuple is a frame number and a raw register mask.
            pressed = ("--keyat", "1", "0FFE")
            released = ("--keyat", "3", "0FFF")
            desktop_frame(exe, interactive, "idle", 5, 0)
            desktop_frame(exe, interactive, "b-only", 5, 0, "--keyat", "1", "0FFD")
            desktop_frame(exe, interactive, "held", 7, 128, *pressed)
            checkpoint = work / "middle.state"
            desktop_frame(exe, interactive, "released", 5, 128, *pressed, *released,
                          "--state-save", checkpoint.name, "4")
            if not checkpoint.is_file() or checkpoint.stat().st_size == 0:
                raise ValueError("missing or empty save state")
            desktop_frame(exe, interactive, "restored", 4, 128, "--state-load", checkpoint.name)
            desktop_frame(exe, interactive, "continued", 5, 0, "--state-load", checkpoint.name, *pressed, *released)
            desktop_frame(exe, interactive, "twice", 7, 0, *pressed, *released, "--keyat", "5", "0FFE")
            checked.append("hmds.exe(5-scenarios+state-roundtrip)")
    return checked


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cmake-dir", default="", help="Optional CMake build directory containing ycore-cli")
    args = ap.parse_args()
    try:
        checked = verify(Path(__file__).resolve().parents[1], args.cmake_dir)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"FAIL: {error}")
        return 1
    print(f"OK: NDS 2D dual-screen & input fixtures checked pixel by pixel via {', '.join(checked)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
