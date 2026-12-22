#!/usr/bin/env python3
"""Receives the crash reports the alpha client sends when it dies. Python 3.9+, no packages needed.

POST /dyn/lucrash.php   what the client calls; the only path the Cloudflare tunnel should expose
GET  /                  crashes grouped by address, for staff; refuses anything that came through the tunnel

The client's body (FUN_00663ab0) is "crashlog=" + base64 of:
  "LUCF" \\0 <crash text> <MARKER> <file name length, 1 byte> <file name> <minidump>
The base64 is not URL-escaped even though the content type says it is, so '+' must be kept as it is.

Player IP addresses are only held in memory for rate limiting; they are never written to disk.
"""
import argparse
import base64
import binascii
import hashlib
import html
import ipaddress
import re
import sqlite3
import struct
import threading
import time
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import unquote_to_bytes

UPLOAD_PATH = "/dyn/lucrash.php"
MAGIC = b"LUCF\0"
MARKER = b"KkK170891tpbkKk__FV_KKKkkkjjwq"

MAX_BODY = 4 * 1024 * 1024
MAX_TEXT = 256 * 1024
MAX_UPLOADS_AT_ONCE = 4
UPLOADS_PER_HOUR = 10         # per player address
UPLOADS_PER_HOUR_ALL = 300    # everyone together
CLEAN_UP_EVERY = 3600         # seconds

EXCEPTIONS = {
    0xC0000005: "access violation", 0xC0000094: "division by zero", 0xC00000FD: "stack overflow",
    0xC000001D: "illegal instruction", 0x80000003: "breakpoint", 0xE06D7363: "C++ exception",
}


class BadReport(ValueError):
    pass


# --- reading a report -------------------------------------------------------------------------------------------

def decode_body(body: bytes):
    """Returns (crash text, minidump bytes); the dump is empty when the client could not write one."""
    if not body.startswith(b"crashlog="):
        raise BadReport("no crashlog field")
    data = body[len(b"crashlog="):]
    if b"%" in data:
        data = unquote_to_bytes(data)
    data = data.replace(b" ", b"+").strip()
    try:
        raw = base64.b64decode(data, validate=True)
    except (binascii.Error, ValueError):
        raise BadReport("not base64")
    if not raw.startswith(MAGIC):
        raise BadReport("no LUCF header")

    text, marker, rest = raw[len(MAGIC):].partition(MARKER)
    dump = b""
    if marker:
        if not rest or len(rest) < 1 + rest[0]:
            raise BadReport("cut off after the file name")
        dump = rest[1 + rest[0]:]
    if dump and not dump.startswith(b"MDMP"):
        raise BadReport("attachment is not a minidump")
    if not dump and not text.strip():
        raise BadReport("empty report")
    return text[:MAX_TEXT].decode("cp1252", "replace"), dump


def analyze_dump(d: bytes) -> dict:
    """Exception, module and call stack of the crashing thread. Raises struct.error on a damaged dump."""
    out = {"key": "unknown", "summary": "no exception in dump", "stack": []}
    count, directory = struct.unpack_from("<II", d, 8)
    streams = {}
    for i in range(min(count, 64)):
        kind, _, rva = struct.unpack_from("<III", d, directory + 12 * i)
        streams.setdefault(kind, rva)

    modules = []
    if 4 in streams:
        n = struct.unpack_from("<I", d, streams[4])[0]
        for i in range(min(n, 1024)):
            base, size, _, _, name_rva = struct.unpack_from("<QIIII", d, streams[4] + 4 + 108 * i)
            length = min(struct.unpack_from("<I", d, name_rva)[0], 1024)
            name = d[name_rva + 4:name_rva + 4 + length].decode("utf-16-le", "replace")
            modules.append((base, size, re.split(r"[\\/]", name)[-1]))

    def where(address):
        for base, size, name in modules:
            if base <= address < base + size:
                # The client always loads at 0x400000, so its addresses match Ghidra as they are.
                if name.lower().endswith(".exe"):
                    return f"{name} 0x{address:08x}"
                return f"{name}+0x{address - base:x}"
        return f"0x{address:08x}"

    if 6 not in streams:
        return out
    ex = streams[6]
    thread_id = struct.unpack_from("<I", d, ex)[0]
    code = struct.unpack_from("<I", d, ex + 8)[0]
    address = struct.unpack_from("<Q", d, ex + 24)[0]
    params = struct.unpack_from("<I", d, ex + 32)[0]
    info = struct.unpack_from("<2Q", d, ex + 40)
    context = struct.unpack_from("<I", d, ex + 164)[0]

    out["key"] = where(address)
    out["summary"] = EXCEPTIONS.get(code, f"exception 0x{code:08x}")
    if code == 0xC0000005 and params >= 2:
        action = {0: "reading", 1: "writing", 8: "executing"}.get(info[0], "accessing")
        out["summary"] += f" {action} 0x{info[1]:08x}"
    out["stack"].append(where(address))

    if 3 in streams:
        ebp = struct.unpack_from("<I", d, context + 0xB4)[0]
        n = struct.unpack_from("<I", d, streams[3])[0]
        for i in range(min(n, 1024)):
            t = streams[3] + 4 + 48 * i
            if struct.unpack_from("<I", d, t)[0] != thread_id:
                continue
            start, size, rva = struct.unpack_from("<QII", d, t + 24)
            while len(out["stack"]) < 40 and start <= ebp <= start + size - 8:
                next_ebp, ret = struct.unpack_from("<II", d, rva + ebp - start)
                if not ret:
                    break
                out["stack"].append(where(ret))
                if next_ebp <= ebp:
                    break
                ebp = next_ebp
            break
    return out


# --- storage ----------------------------------------------------------------------------------------------------

class Store:
    def __init__(self, folder: Path, max_mb: int, max_days: int):
        self.dumps = folder / "dumps"
        self.dumps.mkdir(parents=True, exist_ok=True)
        self.max_bytes = max_mb * 1024 * 1024
        self.max_age = max_days * 86400
        self.lock = threading.Lock()
        self.db = sqlite3.connect(folder / "crashes.sqlite", check_same_thread=False)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA secure_delete = ON")  # overwrite deleted reports instead of only unlinking them
        self.db.execute(
            "CREATE TABLE IF NOT EXISTS reports (id INTEGER PRIMARY KEY AUTOINCREMENT, received INTEGER NOT NULL,"
            " hash TEXT NOT NULL UNIQUE, crash TEXT NOT NULL, summary TEXT NOT NULL, stack TEXT NOT NULL,"
            " text TEXT NOT NULL, dump_size INTEGER NOT NULL)")
        self.db.commit()

    def dump_path(self, report_id: int) -> Path:
        return self.dumps / f"{int(report_id)}.mdmp"

    def add(self, text: str, dump: bytes):
        """Returns the new report id, or None when this exact report is already stored."""
        digest = hashlib.sha256(dump or text.encode("utf-8")).hexdigest()
        info = {"key": "no dump", "summary": "the client could not write a dump", "stack": []}
        if dump:
            try:
                info = analyze_dump(dump)
            except struct.error:
                info = {"key": "unreadable dump", "summary": "the dump is damaged or cut off", "stack": []}
        with self.lock:
            cur = self.db.execute(
                "INSERT OR IGNORE INTO reports (received, hash, crash, summary, stack, text, dump_size)"
                " VALUES (?,?,?,?,?,?,?)",
                (int(time.time()), digest, info["key"], info["summary"], "\n".join(info["stack"]), text, len(dump)))
            if cur.rowcount == 0:
                self.db.rollback()
                return None
            report_id = cur.lastrowid
            try:
                if dump:
                    self.dump_path(report_id).write_bytes(dump)
            except OSError:
                self.db.rollback()
                self.dump_path(report_id).unlink(missing_ok=True)
                raise
            self.db.commit()
            self._clean_up()
        return report_id

    def clean_up_forever(self):
        """Old reports have to go on time even when no new ones come in."""
        while True:
            try:
                with self.lock:
                    self._clean_up()
            except (OSError, sqlite3.Error) as e:
                print(f"cleanup failed, trying again later: {e}", flush=True)
            time.sleep(CLEAN_UP_EVERY)

    def _clean_up(self):
        """Drops reports past the age limit, then the oldest ones until the rest fits the size limit."""
        cutoff = time.time() - self.max_age
        total = 0
        expired = []
        for row in self.db.execute(
                "SELECT id, received, dump_size + length(text) AS size FROM reports ORDER BY id DESC"):
            total += row["size"]
            if row["received"] < cutoff or total > self.max_bytes:
                expired.append(row["id"])
        for report_id in expired:
            self.dump_path(report_id).unlink(missing_ok=True)
            self.db.execute("DELETE FROM reports WHERE id = ?", (report_id,))
        self.db.commit()
        if expired:
            print(f"deleted {len(expired)} old report(s)", flush=True)

    def query(self, sql: str, args=()):
        with self.lock:
            return self.db.execute(sql, args).fetchall()


class RateLimit:
    def __init__(self):
        self.lock = threading.Lock()
        self.seen = {}
        self.everyone = deque()

    def allow(self, address: str) -> bool:
        now = time.time()
        with self.lock:
            while self.everyone and self.everyone[0][0] < now - 3600:
                _, old = self.everyone.popleft()
                self.seen[old] -= 1
                if not self.seen[old]:
                    del self.seen[old]
            if len(self.everyone) >= UPLOADS_PER_HOUR_ALL or self.seen.get(address, 0) >= UPLOADS_PER_HOUR:
                return False
            self.everyone.append((now, address))
            self.seen[address] = self.seen.get(address, 0) + 1
            return True


# --- web --------------------------------------------------------------------------------------------------------

PAGE = """<!doctype html><meta charset="utf-8"><title>Client crashes</title><style>
body{font:15px system-ui,sans-serif;max-width:1000px;margin:2em auto;padding:0 1em;color:#222;background:#fff}
table{border-collapse:collapse;width:100%%}td,th{text-align:left;padding:.4em .8em;border-bottom:1px solid #ddd}
pre{background:#f4f4f4;padding:1em;overflow:auto}</style>%s"""


def when(timestamp: int) -> str:
    return time.strftime("%Y-%m-%d %H:%M", time.localtime(timestamp))


class Handler(BaseHTTPRequestHandler):
    server_version = "CrashCollector"
    sys_version = ""
    timeout = 30
    store: Store
    limit = RateLimit()
    slots = threading.BoundedSemaphore(MAX_UPLOADS_AT_ONCE)

    def reply(self, status: int, body, kind="text/plain; charset=utf-8", extra=()):
        data = body.encode("utf-8") if isinstance(body, str) else body
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'")
        for name, value in extra:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, fmt, *args):  # the default log line contains the address
        print(time.strftime("%Y-%m-%d %H:%M:%S"), fmt % args, flush=True)

    def sender(self) -> str:
        # cloudflared connects from this machine, so the player's address is only in Cloudflare's header.
        try:
            ip = ipaddress.ip_address(self.headers.get("CF-Connecting-IP") or self.client_address[0])
        except ValueError:
            return "invalid"
        return str(ipaddress.ip_network(f"{ip}/64", strict=False)) if ip.version == 6 else str(ip)

    def do_POST(self):
        self.close_connection = True
        if self.path.split("?")[0] != UPLOAD_PATH:
            return self.reply(404, "not found")
        try:
            length = int(self.headers.get("Content-Length", ""))
        except ValueError:
            return self.reply(411, "length required")
        if not 0 < length <= MAX_BODY:
            return self.reply(413, "too large")
        if not self.limit.allow(self.sender()):
            return self.reply(429, "too many reports")
        if not self.slots.acquire(blocking=False):
            return self.reply(503, "busy")
        try:
            body = self.rfile.read(length)
            if len(body) != length:
                return self.reply(400, "incomplete")
            try:
                text, dump = decode_body(body)
            except BadReport as e:
                self.log_message("rejected a report: %s", e)
                return self.reply(400, "bad report")
            report_id = self.store.add(text, dump)
            self.log_message("%s", f"stored report {report_id}" if report_id else "duplicate report")
            self.reply(200, "ok")
        finally:
            self.slots.release()

    def do_GET(self):
        # Staff pages are for this machine only. Tunnel requests carry Cloudflare headers; checking Host as well
        # keeps other websites open in the same browser from reading these pages.
        host = re.sub(r":\d+$", "", self.headers.get("Host", ""))
        if host not in ("localhost", "127.0.0.1") or any(h.lower().startswith("cf-") for h in self.headers):
            return self.reply(404, "not found")
        path = self.path.split("?")[0]
        if path == "/":
            return self.reply(200, self.index(), "text/html; charset=utf-8")
        m = re.fullmatch(r"/report/([0-9]{1,12})(/dump)?", path)
        rows = m and self.store.query("SELECT * FROM reports WHERE id = ?", (int(m[1]),))
        if not rows:
            return self.reply(404, "not found")
        row = rows[0]
        if not m[2]:
            return self.reply(200, self.report(row), "text/html; charset=utf-8")
        dump = self.store.dump_path(row["id"])
        if not dump.is_file():
            return self.reply(404, "not found")
        self.reply(200, dump.read_bytes(), "application/octet-stream",
                   [("Content-Disposition", f'attachment; filename="crash_{row["id"]}.mdmp"')])

    def index(self) -> str:
        out = ["<h1>Client crashes</h1><table><tr><th>Count<th>Crash<th>What<th>Last seen<th>Latest reports"]
        for g in self.store.query(
                "SELECT crash, summary, COUNT(*) AS n, MAX(received) AS last FROM reports"
                " GROUP BY crash ORDER BY n DESC, last DESC LIMIT 200"):
            ids = self.store.query("SELECT id FROM reports WHERE crash = ? ORDER BY id DESC LIMIT 10", (g["crash"],))
            links = " ".join(f'<a href="/report/{r["id"]}">#{r["id"]}</a>' for r in ids)
            out.append(f"<tr><td>{g['n']}<td>{html.escape(g['crash'])}<td>{html.escape(g['summary'])}"
                       f"<td>{when(g['last'])}<td>{links}")
        return PAGE % ("".join(out) + "</table>")

    def report(self, row) -> str:
        link = f'<p><a href="/report/{row["id"]}/dump">Download minidump</a> ({row["dump_size"] // 1024} KB)' \
            if row["dump_size"] else "<p>No minidump was attached."
        return PAGE % (
            f'<p><a href="/">All crashes</a><h1>Report #{row["id"]}</h1>'
            f'<p>{html.escape(row["crash"])}: {html.escape(row["summary"])}<br>{when(row["received"])}{link}'
            f'<h2>Call stack</h2><pre>{html.escape(row["stack"] or "not available")}</pre>'
            f'<h2>Text from the client</h2><pre>{html.escape(row["text"])}</pre>')


def main():
    p = argparse.ArgumentParser(description="Collects crash reports from the alpha client.")
    p.add_argument("--data", type=Path, default=Path(__file__).parent / "data", help="where reports are stored")
    p.add_argument("--bind", default="127.0.0.1")
    p.add_argument("--port", type=int, default=8095)
    p.add_argument("--max-mb", type=int, default=500, help="delete the oldest reports above this total size")
    p.add_argument("--max-days", type=int, default=90, help="delete reports older than this")
    args = p.parse_args()

    Handler.store = Store(args.data, args.max_mb, args.max_days)
    threading.Thread(target=Handler.store.clean_up_forever, daemon=True).start()
    server = ThreadingHTTPServer((args.bind, args.port), Handler)
    server.daemon_threads = True
    print(f"Listening on http://{args.bind}:{args.port} (reports in {args.data})", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
