#!/usr/bin/env python3
"""
Y-Emulator Pure-LAN Save Sync Server (Win64 <-> Android / Linux / macOS).

Zero external dependencies (Python 3 stdlib only), zero cloud / zero telemetry.
Serves a lightweight authenticated LAN web UI + JSON API to transfer battery saves
(.sav / .srm / .mcr / .eep / .fla) and save states (.state) between PC and mobile
devices on the same Wi-Fi network.

Usage:
  python tools/lan_sync.py --dir <saves_folder> [--port 8765] [--pin 123456]
  python tools/lan_sync.py --self-test
"""
import argparse
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import secrets
import socket
import sys
import tempfile
import threading
import urllib.parse
import urllib.request

ALLOWED_EXTS = {".sav", ".srm", ".mcr", ".eep", ".fla", ".state", ".sav0", ".sav1", ".sav2", ".sav3", ".sav4", ".sav5"}
MAX_FILE_BYTES = 32 * 1024 * 1024


def detect_lan_ip() -> str:
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("192.168.1.1", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except OSError:
        return "127.0.0.1"


def sanitize_filename(name: str) -> str:
    if not name or "/" in name or "\\" in name or ".." in name or ":" in name:
        return ""
    p = Path(name)
    if p.name != name:
        return ""
    if p.suffix.lower() not in ALLOWED_EXTS:
        return ""
    return p.name


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


INDEX_HTML = """<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Y-Emulator 局域网存档同步</title>
<style>
body{font-family:system-ui,sans-serif;background:#0f172a;color:#e2e8f0;max-width:720px;margin:24px auto;padding:0 16px}
h1{font-size:1.35rem;color:#38bdf8}.card{background:#1e293b;border-radius:12px;padding:16px;margin:12px 0}
input,button{padding:8px 12px;border-radius:8px;border:1px solid #334155;background:#0f172a;color:#e2e8f0}
button{background:#0284c7;border:none;cursor:pointer;font-weight:600}ul{list-style:none;padding:0}
li{display:flex;justify-content:space-between;align-items:center;padding:8px 0;border-bottom:1px solid #334155}
a{color:#38bdf8;text-decoration:none}code{background:#0f172a;padding:2px 6px;border-radius:4px}
</style></head><body>
<h1>Y-Emulator 纯局域网存档同步（零云端 · 零遥测）</h1>
<div class="card">
  配对码 PIN：<input id="pin" placeholder="6位配对码" style="width:120px">
  <button onclick="refresh()">连接并刷新</button>
</div>
<div class="card">
  <b>上传存档到电脑：</b><input type="file" id="upfile"> <button onclick="upload()">上传</button>
  <div id="msg" style="margin-top:8px;color:#94a3b8;font-size:0.9rem"></div>
</div>
<div class="card"><b>电脑端存档列表</b><ul id="list"></ul></div>
<script>
const p = new URLSearchParams(location.search).get('pin');
if (p) document.getElementById('pin').value = p;
async function refresh(){
  const pin = document.getElementById('pin').value.trim();
  const r = await fetch('/api/list?pin=' + encodeURIComponent(pin));
  if (!r.ok){ document.getElementById('msg').textContent = '配对码错误或拒绝访问'; return; }
  const data = await r.json();
  const ul = document.getElementById('list'); ul.innerHTML = '';
  for (const f of data.files){
    const li = document.createElement('li');
    li.innerHTML = `<span>${f.name} <code>${f.size} B</code></span><a href="/api/file/${encodeURIComponent(f.name)}?pin=${encodeURIComponent(pin)}">下载</a>`;
    ul.appendChild(li);
  }
  document.getElementById('msg').textContent = '已同步列表：' + data.files.length + ' 个存档文件';
}
async function upload(){
  const pin = document.getElementById('pin').value.trim();
  const file = document.getElementById('upfile').files[0];
  if (!file){ alert('请先选择存档文件'); return; }
  const r = await fetch('/api/file/' + encodeURIComponent(file.name) + '?pin=' + encodeURIComponent(pin), {method:'PUT', body:file});
  document.getElementById('msg').textContent = r.ok ? ('上传成功: ' + file.name) : ('上传失败: ' + r.status);
  if (r.ok) refresh();
}
if (p) refresh();
</script></body></html>
"""


def make_handler(save_dir: Path, pin: str):
    class LanSyncHandler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            pass

        def _check_pin(self, query: dict) -> bool:
            got = query.get("pin", [""])[0] or self.headers.get("X-YCore-Pin", "")
            return secrets.compare_digest(got, pin)

        def _send_json(self, code: int, obj: dict):
            raw = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self):
            u = urllib.parse.urlparse(self.path)
            q = urllib.parse.parse_qs(u.query)
            if u.path == "/":
                raw = INDEX_HTML.encode("utf-8")
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)
                return
            if not self._check_pin(q):
                self._send_json(403, {"error": "invalid pin"})
                return
            if u.path == "/api/list":
                files = []
                if save_dir.exists():
                    for p in sorted(save_dir.iterdir()):
                        if p.is_file() and sanitize_filename(p.name):
                            data = p.read_bytes()
                            files.append({"name": p.name, "size": len(data), "sha256": sha256_bytes(data)})
                self._send_json(200, {"files": files})
                return
            if u.path.startswith("/api/file/"):
                name = sanitize_filename(urllib.parse.unquote(u.path[len("/api/file/"):]))
                if not name:
                    self._send_json(400, {"error": "invalid filename"})
                    return
                target = save_dir / name
                if not target.is_file():
                    self._send_json(404, {"error": "not found"})
                    return
                data = target.read_bytes()
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(data)))
                self.send_header("X-YCore-Sha256", sha256_bytes(data))
                self.end_headers()
                self.wfile.write(data)
                return
            self._send_json(404, {"error": "unknown endpoint"})

        def do_PUT(self):
            u = urllib.parse.urlparse(self.path)
            q = urllib.parse.parse_qs(u.query)
            if not self._check_pin(q):
                self._send_json(403, {"error": "invalid pin"})
                return
            if not u.path.startswith("/api/file/"):
                self._send_json(404, {"error": "unknown endpoint"})
                return
            name = sanitize_filename(urllib.parse.unquote(u.path[len("/api/file/"):]))
            if not name:
                self._send_json(400, {"error": "invalid filename or extension"})
                return
            clen = int(self.headers.get("Content-Length", "0"))
            if clen <= 0 or clen > MAX_FILE_BYTES:
                self._send_json(413, {"error": "file too large or empty"})
                return
            body = self.rfile.read(clen)
            atomic_write(save_dir / name, body)
            self._send_json(200, {"ok": True, "name": name, "size": len(body), "sha256": sha256_bytes(body)})

    return LanSyncHandler


def run_self_test() -> int:
    with tempfile.TemporaryDirectory(prefix="ycore_lansync_") as td:
        save_dir = Path(td)
        pin = "654321"
        srv = ThreadingHTTPServer(("127.0.0.1", 0), make_handler(save_dir, pin))
        port = srv.server_address[1]
        th = threading.Thread(target=srv.serve_forever, daemon=True)
        th.start()
        try:
            base = f"http://127.0.0.1:{port}"
            # 1. Wrong PIN must return 403
            try:
                urllib.request.urlopen(f"{base}/api/list?pin=000000")
                print("[FAIL] wrong pin was accepted")
                return 1
            except urllib.error.HTTPError as e:
                assert e.code == 403
            # 2. Path traversal must be rejected (400)
            req_bad = urllib.request.Request(f"{base}/api/file/..%2Fevil.sav?pin={pin}", data=b"x", method="PUT")
            try:
                urllib.request.urlopen(req_bad)
                print("[FAIL] traversal accepted")
                return 1
            except urllib.error.HTTPError as e:
                assert e.code == 400
            # 3. Valid upload + list + download roundtrip with SHA-256 verification
            payload = b"YCORE_SAVE_SYNC_TEST_PAYLOAD" * 100
            req_put = urllib.request.Request(f"{base}/api/file/harvest_moon.sav?pin={pin}", data=payload, method="PUT")
            with urllib.request.urlopen(req_put) as resp:
                info = json.loads(resp.read().decode("utf-8"))
                assert info["ok"] and info["sha256"] == sha256_bytes(payload)
            with urllib.request.urlopen(f"{base}/api/list?pin={pin}") as resp:
                lst = json.loads(resp.read().decode("utf-8"))
                assert len(lst["files"]) == 1 and lst["files"][0]["name"] == "harvest_moon.sav"
            with urllib.request.urlopen(f"{base}/api/file/harvest_moon.sav?pin={pin}") as resp:
                got = resp.read()
                assert got == payload and resp.headers.get("X-YCore-Sha256") == sha256_bytes(payload)
            print(f"[OK] lan_sync self-test passed (auth, traversal guard, atomic PUT/GET + SHA-256 on port {port})")
            return 0
        finally:
            srv.shutdown()
            srv.server_close()


def main() -> int:
    ap = argparse.ArgumentParser(description="Y-Emulator Pure-LAN Save Sync Server")
    ap.add_argument("--dir", default="saves", help="Directory containing .sav/.mcr/.state files")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--pin", default="", help="6-digit pairing PIN (random if omitted)")
    ap.add_argument("--self-test", action="store_true", help="Run automated loopback verification and exit")
    args = ap.parse_args()
    if args.self_test:
        return run_self_test()
    pin = args.pin or f"{secrets.randbelow(900000) + 100000}"
    save_dir = Path(args.dir).resolve()
    save_dir.mkdir(parents=True, exist_ok=True)
    ip = detect_lan_ip()
    url = f"http://{ip}:{args.port}/?pin={pin}"
    print("=" * 60)
    print("  Y-Emulator 纯局域网存档同步已启动（零云端 · 仅限当前 Wi-Fi）")
    print(f"  同步目录 : {save_dir}")
    print(f"  访问地址 : {url}")
    print(f"  安全 PIN : {pin}")
    print("  按 Ctrl+C 停止服务")
    print("=" * 60)
    srv = ThreadingHTTPServer(("0.0.0.0", args.port), make_handler(save_dir, pin))
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        print("\n[OK] 局域网存档同步服务已安全关闭")
    finally:
        srv.server_close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
