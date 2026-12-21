# -*- coding: utf-8 -*-
"""tools/probes/dist_layout.py —— 发行目录完整性 + PE 依赖检查（R1473）

两件事（都不依赖 objdump，纯 Python 读 PE）：
  1) `dist/Y-*-win64/` 必须含 10 个必备项（README/VERSION/MANIFEST/启动.cmd/theme.json/rom/…）；
  2) `hmds.exe` 的导入表里若有**非系统 DLL**，必须随包存在（否则用户双击就缺 DLL）。
"""
import io
import os
import struct
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DIST = os.path.join(paths.REPO, "dist")

REQUIRED = [
    "hmds.exe", "README.txt", "VERSION.txt", "MANIFEST.txt",
    u"\u542f\u52a8.cmd", "theme.json", "display.json", "roms.json",
    u"\u5185\u6d4b\u8bf4\u660e.txt", "rom",
]

SYSTEM_DLLS = {
    "kernel32.dll", "user32.dll", "gdi32.dll", "gdiplus.dll", "advapi32.dll", "shell32.dll",
    "winmm.dll", "comdlg32.dll", "ole32.dll", "imm32.dll", "msvcrt.dll",
    "ntdll.dll", "ws2_32.dll", "shlwapi.dll", "oleaut32.dll", "uuid.dll",
    "comctl32.dll", "dwmapi.dll", "uxtheme.dll", "setupapi.dll", "version.dll",
}


def latest_dist():
    if not os.path.isdir(DIST):
        return None
    cands = [d for d in os.listdir(DIST)
             if d.startswith("Y-") and d.endswith("-win64") and os.path.isdir(os.path.join(DIST, d))]
    return os.path.join(DIST, sorted(cands)[-1]) if cands else None


def pe_imports(exe):
    """极简 PE 导入表解析：返回 DLL 名列表（失败返回 []）。"""
    try:
        data = open(exe, "rb").read()
        if data[:2] != b"MZ":
            return []
        e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
        if data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
            return []
        coff = e_lfanew + 4
        opt_off = coff + 20
        magic = struct.unpack_from("<H", data, opt_off)[0]
        plus = (magic == 0x20B)
        dd_off = opt_off + (112 if plus else 96)
        imp_rva = struct.unpack_from("<I", data, dd_off + 8)[0]
        if not imp_rva:
            return []
        # 用节表做 RVA→文件偏移
        nsec = struct.unpack_from("<H", data, coff + 2)[0]
        opt_size = struct.unpack_from("<H", data, coff + 16)[0]
        sec_off = opt_off + opt_size
        def rva2off(rva):
            for i in range(nsec):
                s = sec_off + i * 40
                va = struct.unpack_from("<I", data, s + 12)[0]
                raw = struct.unpack_from("<I", data, s + 20)[0]
                vsz = struct.unpack_from("<I", data, s + 8)[0]
                if va <= rva < va + max(vsz, 1):
                    return raw + (rva - va)
            return None
        off = rva2off(imp_rva)
        if off is None:
            return []
        out = []
        for k in range(64):
            p = off + k * 20
            name_rva = struct.unpack_from("<I", data, p + 12)[0]
            if name_rva == 0:
                break
            no = rva2off(name_rva)
            if no is None:
                break
            end = data.find(b"\0", no)
            out.append(data[no:end].decode("ascii", "replace"))
        return out
    except Exception:
        return []


def is_system(dll):
    d = dll.lower()
    if d in SYSTEM_DLLS:
        return True
    # Windows 10+ 自带的 Universal CRT / API Set
    return d.startswith("api-ms-win-") or d.startswith("ext-ms-")


def probe():
    d = latest_dist()
    problems = []
    if d is None:
        return False, u"dist/ \u4e0b\u6ca1\u6709 Y-*-win64 \u76ee\u5f55", []
    for name in REQUIRED:
        if not os.path.exists(os.path.join(d, name)):
            problems.append(u"\u7f3a %s" % name)
    exe = os.path.join(d, "hmds.exe")
    non_sys = [x for x in pe_imports(exe) if not is_system(x)]
    for dll in non_sys:
        if not os.path.exists(os.path.join(d, dll)):
            problems.append(u"\u975e\u7cfb\u7edf DLL \u672a\u968f\u5305: %s" % dll)
    # ★ R1477：ZIP 与目录必须同步（文件名集合一致）
    zips = [z for z in os.listdir(DIST) if z.startswith("Y-") and z.endswith("-win64.zip")]
    zip_msg = u""
    if zips:
        want_zip = os.path.basename(d) + ".zip"
        zpath = os.path.join(DIST, want_zip if want_zip in zips else sorted(zips)[-1])
        try:
            with zipfile.ZipFile(zpath) as zf:
                names = set()
                for n in zf.namelist():
                    base = n.replace("\\", "/").split("/")
                    if base and base[0] and len(base) > 1:
                        names.add(base[1] if len(base) > 2 else base[-1])
                # 只核对必备项：运行产物（emu_log.txt）与占位说明不属于契约
                dir_files = set(x for x in REQUIRED if os.path.exists(os.path.join(d, x)))
                missing_in_zip = sorted(f for f in dir_files if f and f not in names and not f.endswith(".bak"))
                zip_msg = u" · ZIP %s" % ("一致" if not missing_in_zip else "缺 %d 项" % len(missing_in_zip))
                for f in missing_in_zip[:5]:
                    problems.append(u"ZIP 缺文件: %s" % f)
        except Exception as e:
            problems.append(u"ZIP 读取失败: %s" % e)
            zip_msg = u" · ZIP 读取失败"

    ok = not problems
    detail = u"\u53d1\u884c\u76ee\u5f55 %s \u00b7 \u5fc5\u5907\u9879 %d \u00b7 \u975e\u7cfb\u7edf DLL %d \u00b7 \u95ee\u9898 %d%s" % (
        os.path.basename(d), len(REQUIRED), len(non_sys), len(problems), zip_msg)
    return ok, detail, problems


def run():
    ok, d, _p = probe()
    return (ok, d)


def main():
    ok, d, bad = probe()
    print(d)
    for b in bad:
        print("  [BAD] " + b)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
