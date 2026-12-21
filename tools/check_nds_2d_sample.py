"""Regenerate the NDS sample and exercise both desktop ROM entry paths."""
import hashlib
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_nds_2d_frame import check_frame


def regenerate(root, work, name, expected_sha, *options):
    generated = work / name
    subprocess.run([sys.executable, root / "tools" / "mk_nds_2d_sample.py", *options, generated],
                   check=True, capture_output=True, timeout=30)
    data = generated.read_bytes()
    if data != (root / "samples" / name).read_bytes() or hashlib.sha256(data).hexdigest() != expected_sha:
        raise ValueError(f"{name}: generator, tracked ROM or documented SHA-256 differs")
    return generated


def desktop_frame(exe, rom, name, frames, tile_x, *options):
    output = rom.parent / f"{name}.bmp"
    subprocess.run([exe, rom.name, "--test", str(frames), *options, "--shot", output.name],
                   cwd=rom.parent, check=True, capture_output=True, timeout=30)
    check_frame(output.read_bytes(), tile_x=tile_x)


def verify(root):
    exe = root / "build" / "hmds.exe"
    doc = (root / "docs" / "NDS_SAMPLE.md").read_text(encoding="utf-8")
    baselines = dict(re.findall(r"^\| (ROM SHA-256|INPUT SHA-256|TOP|BOT) \| `([0-9A-Fa-f]+)` \|$", doc, re.M))
    with tempfile.TemporaryDirectory(dir=root / "build", prefix="nds-2d-") as tmp:
        work = Path(tmp)
        generated = regenerate(root, work, "nds-2d.nds", baselines.get("ROM SHA-256"))
        desktop_frame(exe, generated, "desktop", 3, 0)
        play = subprocess.run([exe, "--play", generated.name, "--play-frames", "3",
                               "--play-hash", "--play-shot", "play.bmp"],
                              cwd=work, check=True, capture_output=True, timeout=30)
        check_frame((work / "play.bmp").read_bytes())
        hashes = re.findall(r"^播放屏幕哈希 nds 屏(\d+) ([0-9A-F]{16})\s*$",
                            play.stdout.decode("utf-8"), re.M)
        if hashes != [("0", baselines.get("TOP")), ("1", baselines.get("BOT"))]:
            raise ValueError(f"screen hash mismatch: {hashes}")

        interactive = regenerate(root, work, "nds-2d-input.nds", baselines.get("INPUT SHA-256"), "--interactive")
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


def main():
    try:
        verify(Path(__file__).resolve().parents[1])
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f"FAIL: {error}")
        return 1
    print("OK: static ROM/screens and interactive ROM, five KEYINPUT scenarios and cross-process save/load/continue checked pixel by pixel")
    return 0


if __name__ == "__main__":
    sys.exit(main())
