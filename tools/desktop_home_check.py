"""Isolated Windows startup check. Run with build/hmds.exe [--picker] for optional native dialog tests."""
import ctypes as c
from ctypes import wintypes as w
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

sys.path = [p for p in sys.path if Path(p).resolve() != Path(__file__).resolve().parent]
from PIL import Image

USER = c.WinDLL("user32", use_last_error=True)
CALLBACK = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)


def bind(lib, name, result, *args):
    func = getattr(lib, name)
    func.argtypes, func.restype = args, result
    return func


enum = bind(USER, "EnumWindows", w.BOOL, CALLBACK, w.LPARAM)
pid_of = bind(USER, "GetWindowThreadProcessId", w.DWORD, w.HWND, c.POINTER(w.DWORD))
win_class = bind(USER, "GetClassNameW", c.c_int, w.HWND, w.LPWSTR, c.c_int)
win_text = bind(USER, "GetWindowTextW", c.c_int, w.HWND, w.LPWSTR, c.c_int)
post = bind(USER, "PostMessageW", w.BOOL, w.HWND, w.UINT, w.WPARAM, w.LPARAM)
def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def owned(proc, hwnd):
    pid, name = w.DWORD(), c.create_unicode_buffer(128)
    pid_of(hwnd, c.byref(pid))
    win_class(hwnd, name, len(name))
    return proc.poll() is None and proc.pid == pid.value and name.value == "HmdsEmuWnd"


def find_window(proc):
    hits = []

    @CALLBACK
    def visit(hwnd, _):
        if owned(proc, hwnd):
            hits.append(hwnd)
        return True

    enum(visit, 0)
    return hits[0] if hits else None


def title(hwnd):
    buf = c.create_unicode_buffer(512)
    win_text(hwnd, buf, len(buf))
    return buf.value


def wait_for(proc, predicate, label, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        require(proc.poll() is None, f"{label}: unexpected exit {proc.returncode}")
        result = predicate()
        if result:
            return result
        time.sleep(0.05)
    hwnd = find_window(proc)
    raise RuntimeError(f"{label}: timeout ({title(hwnd) if hwnd else 'no window'})")


def screenshot(proc, hwnd, path):
    require(owned(proc, hwnd), "test window no longer available")
    raw = path.parent / ("client-play.bmp" if path.name == "playing.png" else "client-home.bmp")
    wait_for(proc, raw.is_file, raw.name)
    with Image.open(raw) as img:
        require(img.getcolors(2) is None, "blank client frame")
        img.save(path)
        return img.size


def check_idle(folder, count):
    games = json.loads((folder / "library.json").read_text(encoding="utf-8"))["entries"]
    require(len(games) == count, f"expected {count} entries, got {games}")
    require(all(not e["plays"] and not e["lastPlayed"] for e in games), "auto-played ROM")
    saves = [f for f in folder.rglob("*") if f.suffix.lower() in {".state", ".sav", ".srm"}]
    require(not saves, f"unexpected save files {saves}")


child_edit = bind(USER, "FindWindowExW", w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
visible = bind(USER, "IsWindowVisible", w.BOOL, w.HWND)


def exercise(folder, proc, hwnd, width, height, restart=False):
    # The only recipients are the disposable process and its native edit control.
    # No SendInput, clipboard, system-wide shortcuts or screenshots of the desktop.
    logical = max(448, width * 768 // height)
    left = (logical-1520)//2 if logical > 1576 else (28 if logical >= 850 else 16)
    right = logical-left
    columns = 4 if logical >= 1380 else 3 if logical >= 948 else 2 if logical >= 648 else 1
    capacity = columns*6

    def post_local(target, msg, wp=0, lp=0):
        sender = w.DWORD()
        pid_of(target, c.byref(sender))
        require(owned(proc, hwnd) and sender.value == proc.pid, "test control no longer owned")
        require(post(target, msg, wp, lp), "post failed")

    def click(x, y):
        where = round(width*x/logical) | (round(height*y/768) << 16)
        post_local(hwnd, 0x201, 1, where)
        post_local(hwnd, 0x202, 0, where)

    def state():
        lines = (folder / "emu_log.txt").read_text(encoding="utf-8", errors="ignore").splitlines()
        found = [ln.split("home-check ")[-1] for ln in lines if "home-check tab=" in ln]
        return dict((k, int(v)) for k, v in re.findall(r"(\w+)=(\d+)", found[-1])) if found else {}

    def until(**fields):
        def ok():
            last = state()
            return last if all(last.get(k) == v for k, v in fields.items()) else None
        try:
            return wait_for(proc, ok, repr(fields), seconds=4)
        except RuntimeError as exc:
            raise RuntimeError(f"{exc}, last state {state()}") from exc

    def read(file):
        return json.loads((folder / file).read_text(encoding="utf-8"))

    def snap(label):
        time.sleep(0.1)
        screenshot(proc, hwnd, folder / (label+".png"))

    def type_query(query):
        click(right-240, 34)
        until(search=1)
        field = wait_for(proc, lambda: child_edit(hwnd, None, "Edit", None), "native EDIT")
        require(visible(field), "hidden search field")
        for ch in query:
            post_local(field, 0x102, ord(ch), 1)  # WM_CHAR as committed by the input method
        return field

    if restart:
        until(tab=2, count=73, sel=0, hd=1, sort=2)
        edit = type_query("星野 FROG")
        until(count=1, search=1)
        post_local(edit, 0x100, 13, 1)
        wait_for(proc, lambda: "星野" in title(hwnd) and "nds" in title(hwnd), "search launch")
        games = read("library.json")["entries"]
        played = [g for g in games if g["plays"]]
        require(len(played)==1 and "星野" in played[0]["title"] and played[0]["plays"]==1,
                f"wrong game or duplicate launch: {played}")
        print("PASS preferences survive restart, Enter starts the only result", flush=True)
        return

    until(tab=2, count=73, sel=0, top=0, sort=1, hd=0)
    # A partial hover repaint must restore the very same pixels on leave.
    raw = folder / "client-home.bmp"
    post_local(hwnd, 0x2A3)
    until(hover=0)
    idle = raw.read_bytes()
    where = round(width*(left+120)/logical) | (round(height*351/768) << 16)
    post_local(hwnd, 0x200, 0, where)
    until(hover=64)
    require(raw.read_bytes() != idle, "hover feedback missing")
    post_local(hwnd, 0x2A3)
    until(hover=0)
    require(raw.read_bytes() == idle, "mouse leave did not restore pixels")
    # Go past the former 64-entry draw limit and bookmark the very last item.
    last = 72//capacity*capacity
    for page in range(capacity, last+1, capacity):
        click(right-16, 746)
        until(top=page, sel=page)
    snap("last-page")
    click(left+192, 211)
    wait_for(proc, lambda: any(e["fav"] for e in read("library.json")["entries"]), "favorite")
    games = read("library.json")["entries"]
    require([e["title"] for e in games if e["fav"]] == ["072 星野 FROG"], "wrong favorite")
    click(left+241, 211)
    until(tags=1)
    click(logical//2, 246)
    wait_for(proc, lambda: any(e["tags"] for e in read("library.json")["entries"]), "tag")
    snap("tag-editor")
    click(logical//2+156, 190)
    until(tags=0, sel=last)
    click(left+238, 291)
    until(tab=1, count=1)
    click(left+130, 291)
    until(tab=0, count=0)
    snap("recent-empty")
    click(logical//2, 555)
    until(tab=2, count=73)
    print("PASS 73 items, paging, last item favorite, tags, tabs and empty view", flush=True)
    click(right-74, 34)
    until(hd=1)
    click(right-104, 291)
    until(sort=2)
    click(right-219, 291)
    wait_for(proc, lambda: state().get("count") in (1,72), "platform")
    previous = state()["count"]
    click(right-219, 291)
    until(count=73-previous)
    click(right-219, 291)
    until(count=73)
    edit = type_query("星野F")
    until(search=1, count=0)
    post_local(edit, 0x102, 8, 1)
    until(search=1, count=1)
    snap("search")
    post_local(edit, 0x100, 27, 1)
    until(search=0, count=73)
    edit = type_query("core:nds +动作 FROG")
    until(search=1, count=1)
    click(right-196, 35)  # clear button
    until(search=0, count=73, sort=2, hd=1)
    check_idle(folder, 73)
    print("PASS HD toggle, sort, filter, Chinese and tag query, Backspace/Esc/clear", flush=True)
    click(right-17, 35)
    until(settings=1)
    click(logical//2, 207)
    wait_for(proc, lambda: (folder/"display.json").exists() and
             read("display.json").get("ndsHdScale")==2, "scale setting")
    until(settings=1, scale=2)
    snap("settings")
    click(logical//2+165, 148)
    until(group=2)
    click(logical//2, 207)
    until(lang=1)
    require(read("i18n.json")["lang"] == 1, "language not saved")
    snap("language")
    click(logical//2+246, 97)
    until(settings=0)
    snap("english")
    check_idle(folder, 73)
    print("PASS settings mouse controls, NDS scaling and language, no accidental launch", flush=True)


def exercise_picker(folder, proc, hwnd, width, height, sample):
    """Opt-in: drive only the test process's Win32 file chooser, never global input."""
    logical = max(448, width * 768 // height)
    right = logical - ((logical-1520)//2 if logical > 1576 else (28 if logical >= 850 else 16))
    unit = 114 if logical >= 690 else 36
    add = right - 60 - 2*unit - (57 if logical >= 810 else 18)
    send = bind(USER, "SendMessageTimeoutW", c.c_ssize_t, w.HWND, w.UINT, w.WPARAM, w.LPARAM,
                w.UINT, w.UINT, c.c_void_p)
    item = bind(USER, "GetDlgItem", w.HWND, w.HWND, c.c_int)
    children = bind(USER, "EnumChildWindows", w.BOOL, w.HWND, CALLBACK, w.LPARAM)
    external = folder.parent / "原文件 个人收藏"
    external.mkdir()
    games = [external / name for name in ("茶园 甲.nds", "茶园 乙.nds")]
    data = sample.read_bytes()
    for path in games:
        path.write_bytes(data)

    def ours(handle):
        pid = w.DWORD()
        return handle and pid_of(handle, c.byref(pid)) and pid.value == proc.pid and proc.poll() is None

    def dialog():
        windows = []

        @CALLBACK
        def visit(win, _):
            if ours(win) and title(win) in ("添加游戏", "Add games"):
                windows.append(win)
            return True

        enum(visit, 0)
        return windows[0] if windows else None

    def filename_field(dlg):
        fields = []

        @CALLBACK
        def visit(win, _):
            name = c.create_unicode_buffer(128)
            win_class(win, name, len(name))
            if name.value == "Edit" and visible(win) and ours(win):
                fields.append(win)
            return True

        combo = item(dlg, 0x47c)  # cmb13 in the Explorer-style common dialog
        if combo and ours(combo):
            children(combo, visit, 0)
        field = fields[0] if len(fields) == 1 else item(dlg, 0x480)
        return field if ours(field) else None

    def choose(paths, first=False):
        x, y = (logical//2, 555) if first else (add, 291)
        position = round(width*x/logical) | (round(height*y/768) << 16)
        require(owned(proc, hwnd), "lost test window")
        require(post(hwnd, 0x201, 1, position) and post(hwnd, 0x202, 0, position), "picker click")
        dlg = wait_for(proc, dialog, "picker")
        try:
            field = wait_for(proc, lambda: filename_field(dlg), "file name edit")
            if paths:
                names = c.create_unicode_buffer(" ".join(f'"{f}"' for f in paths))
                require(ours(field) and send(field, 0xC, 0, c.addressof(names), 2, 3000, None), "file name")
            require(ours(dlg) and post(dlg, 0x111, 1 if paths else 2, 0), "picker action")
            wait_for(proc, lambda: not dialog(), "close picker")
        finally:
            if ours(dlg):
                post(dlg, 0x10, 0, 0)

    choose(games, first=True)
    library = folder / "library.json"

    def added():
        try:
            rows = json.loads(library.read_text(encoding="utf-8"))["entries"]
            return rows if len(rows) == 2 else None
        except (FileNotFoundError, json.JSONDecodeError):
            return None

    entries = wait_for(proc, added, "multi-select")
    require({e["path"] for e in entries} == {g.as_posix() for g in games}, "original paths")
    choose(games[:1])
    choose([])
    require(added() == entries, "duplicate or cancellation changed the library")
    require(not list((folder / "rom").glob("*.nds")), "unexpected copy")
    require(set(external.iterdir()) == set(games) and all(g.read_bytes() == data for g in games),
            "source folder modified")
    print("PASS native multi-select, original Chinese paths with spaces, duplicate, cancel", flush=True)


def check(folder, label, count, play=False, steps=False, restart=False, picker=None):
    for f in (folder / "client-home.bmp", folder / "client-play.bmp"):
        if f.is_file():
            f.rename(folder / (label + "-prev-" + f.name))
    startup = subprocess.STARTUPINFO()
    startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 4  # SW_SHOWNOACTIVATE
    proc = subprocess.Popen([str(folder / "hmds.exe")], cwd=folder, env=dict(os.environ, HMDS_DESKTOP_CHECK="steps" if steps else "1"),
                            creationflags=subprocess.CREATE_NO_WINDOW, startupinfo=startup)
    hwnd = None
    try:
        hwnd = wait_for(proc, lambda: find_window(proc), label)
        wait_for(proc, lambda: "游戏库" in title(hwnd), label)
        time.sleep(1.3)  # allow the normal periodic title refresh
        require("游戏库" in title(hwnd), f"library was replaced by {title(hwnd)}")
        if not play:
            check_idle(folder, count)
        width, height = screenshot(proc, hwnd, folder / (label + ".png"))
        print(label, title(hwnd), width, height, flush=True)
        if picker is not None:
            exercise_picker(folder, proc, hwnd, width, height, picker)
            count = 2
        elif steps:
            exercise(folder, proc, hwnd, width, height, restart)
        elif play:
            logical = max(448, width * 768 // height)
            x, y = round(width * 160 / logical), round(height * 351 / 768)
            for message in (0x201, 0x202, 0x203, 0x202):  # down, up, double-click, up
                require(owned(proc, hwnd), "lost test window")
                require(post(hwnd, message, int(message != 0x202), x | (y << 16)), "post failed")
                time.sleep(0.04)
            wait_for(proc, lambda: "牧场物语精灵驿站" in title(hwnd) and "nds" in title(hwnd), "play")
            games = json.loads((folder / "library.json").read_text(encoding="utf-8"))["entries"]
            require(games[0]["plays"] == 1, f"expected exactly one launch, got {games}")
            screenshot(proc, hwnd, folder / "playing.png")
            print("playing", title(hwnd), flush=True)
    finally:
        if hwnd and owned(proc, hwnd):
            post(hwnd, 0x10, 0, 0)  # WM_CLOSE
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()  # only the disposable child started by this script
            proc.wait()
            raise
    require(proc.returncode == 0, f"{label}: exit {proc.returncode}")
    log = (folder / "emu_log.txt").read_bytes()
    (folder / f"{label}.log").write_bytes(log)
    loads = log.count("ROM 载入:".encode("utf-8"))
    require(loads == int(play), f"{label}: unexpected number of NDS loads {loads}")
    if not play:
        check_idle(folder, count)


if __name__ == "__main__":
    USER.SetProcessDPIAware()
    exe = Path(sys.argv[1]).resolve(strict=True)
    sample = exe.parent.parent / "samples" / "nds-2d-input.nds"
    require(exe.name.lower() == "hmds.exe" and sample.is_file(), "expected build/hmds.exe")
    folder = Path(tempfile.mkdtemp(prefix="home-", dir=exe.parent))
    print("Artifacts", folder, flush=True)
    shutil.copyfile(exe, folder / "hmds.exe")
    (folder / "rom").mkdir()
    check(folder, "empty", 0)
    # Give the project test pattern the previous hardcoded name to catch auto-start.
    shutil.copyfile(sample, folder / "rom" / "牧场物语精灵驿站.nds")
    check(folder, "idle", 1)
    sav = folder / "rom" / "牧场物语精灵驿站.sav"
    fixture = bytes(range(256)) * 2048
    sav.write_bytes(fixture)
    check(folder, "library", 1, play=True)
    require("存档: 载入".encode() in (folder / "library.log").read_bytes(), "battery save skipped")
    require(sav.read_bytes() == fixture, "unexpected battery write")
    # A second, separate library with enough games to exercise multiple pages.
    many = folder / "many"
    (many / "rom").mkdir(parents=True)
    shutil.copyfile(exe, many / "hmds.exe")
    for i in range(72):
        suffix = "gba" if i == 12 else "nds"
        (many / "rom" / f"{i:03} 练习.{suffix}").touch()
    shutil.copyfile(sample, many / "rom" / "072 星野 FROG.nds")
    (many / "window.json").write_text('{"x":30,"y":50,"w":1152,"h":850}', encoding="utf-8")
    (many / "i18n.json").write_text('{"lang":0}', encoding="utf-8")
    check(many, "paging", 73, steps=True)
    check(many, "restored", 73, play=True, steps=True, restart=True)
    if "--picker" in sys.argv[2:]:
        empty = folder / "picker"
        (empty / "rom").mkdir(parents=True)
        shutil.copyfile(exe, empty / "hmds.exe")
        check(empty, "add", 0, picker=sample)
    print("PASS")
