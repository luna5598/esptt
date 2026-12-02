"""Run the MO companion sensor lab on the local computer."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import math
from pathlib import Path
import re
import secrets
import sys
import time
import webbrowser
from threading import Lock, Thread
from urllib.parse import parse_qs, urlsplit

from core import load, snapshot

HERE = Path(__file__).resolve().parent
UINT32_MAX = (1 << 32) - 1


class Bench:
    def __init__(self, library_path=None):
        self.core = load(library_path)
        self.restart("normal")

    def restart(self, profile):
        boot = secrets.randbits(64) or 1
        if not self.core.bench_boot_profile(boot, profile.encode("ascii")):
            raise ValueError("Invalid bench startup profile")
        self.boot = boot
        self.started = time.monotonic_ns()
        self.slot_count = len(self.snapshot()["slots"])
        self.tick()

    def now(self):
        return (time.monotonic_ns() - self.started) // 1_000_000

    def tick(self):
        now = self.now()
        for index in range(self.slot_count):
            wave = math.sin(now / 6100 + index * 1.3)
            self.core.bench_tick(index, now, round(2210 + index * 42 + 95 * wave),
                                 round(4800 + 210 * wave))

    def snapshot(self):
        return snapshot(self.core, self.now())

    def action(self, path, query):
        def number(name, pattern, limit, base=10):
            values = query.get(name, [])
            if len(values) != 1 or not re.fullmatch(pattern, values[0]):
                raise ValueError
            value = int(values[0], base)
            if value > limit:
                raise ValueError
            return value

        boot = number("boot", r"[0-9a-fA-F]{16}", (1 << 64) - 1, 16)
        if path == "/sim/reboot":
            if boot != self.boot:
                return 2
            profiles = query.get("profile", [])
            if len(profiles) != 1 or not re.fullmatch(r"[a-z-]+", profiles[0]):
                raise ValueError("Invalid bench startup profile")
            self.restart(profiles[0])
            return 0
        if path == "/sim/bus":
            if boot != self.boot:
                return 2
            self.core.bench_upstream_lines(number("mode", "[0-2]", 2))
            self.tick()
            return 0
        idx = number("slot", r"[0-9]", self.slot_count - 1)
        gen = number("gen", r"[0-9]{1,10}", UINT32_MAX)
        now = self.now()
        if path in ("/sim/presence", "/sim/distance", "/sim/fault", "/sim/branch"):
            if boot != self.boot:
                return 2
            slot = self.snapshot()["slots"][idx]
            if gen != slot["generation"]:
                return 3
            if path == "/sim/presence":
                if number("present", "[01]", 1):
                    kind = number("tip", "[12]", 2) if "tip" in query else 1
                    self.core.bench_attach(idx, kind == 2)
                else:
                    self.core.bench_contact(idx, False)
            elif path == "/sim/branch":
                self.core.bench_branch_lines(idx, number("mode", "[0-2]", 2))
            elif path == "/sim/distance":
                if slot["tip"] != 2:
                    return 9
                self.core.bench_distance(idx, number("mm", r"[0-9]{1,5}", 32767))
            else:
                self.core.bench_fault(idx, number("mode", "[0-3]", 3))
            self.tick()
            return 0
        run = number("run", r"[0-9]{1,10}", UINT32_MAX)
        if path == "/sim/voice":
            phrases = query.get("phrase", [])
            if len(phrases) != 1 or "\x00" in phrases[0]:
                raise ValueError
            action = self.core.mo_phrase_action(phrases[0].encode())
        elif path == "/sim/button":
            action = self.core.mo_button_action(number("key", "[1-3]", 3), idx)
        elif path == "/api/action":
            action = number("action", "[1-4]", 4)
        else:
            action = 1 if path == "/api/start" else 3
        if not action:
            raise ValueError
        return self.core.mo_dispatch(action, boot, idx, gen, now, run)


class BenchServer(ThreadingHTTPServer):
    def service_actions(self):
        with self.lock:
            self.bench.tick()


class Handler(BaseHTTPRequestHandler):
    def reply(self, status, data, mime="application/json"):
        if mime == "application/json":
            data = json.dumps(data, ensure_ascii=False)
        data = data.encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path = urlsplit(self.path).path
        if path == "/":
            self.reply(200, self.server.page, "text/html")
        elif path == "/api/state":
            with self.server.lock:
                snapshot = self.server.bench.snapshot()
            self.reply(200, snapshot)
        else:
            self.send_error(404)

    def do_POST(self):
        req = urlsplit(self.path)
        if req.path not in ("/api/start", "/api/resume", "/api/action", "/sim/presence", "/sim/fault",
                            "/sim/distance", "/sim/branch", "/sim/bus", "/sim/reboot", "/sim/button", "/sim/voice"):
            return self.send_error(404)
        host = self.headers.get("Host")
        if (self.headers.get("X-MOBan-UI") != "1" or
                host not in {f"127.0.0.1:{self.server.server_port}", f"localhost:{self.server.server_port}"} or
                self.headers.get("Origin") not in (None, "http://" + host)):
            return self.reply(403, {"error": "Local UI required"})
        try:
            with self.server.lock:
                rc = self.server.bench.action(req.path, parse_qs(req.query, max_num_fields=5))
        except ValueError:
            return self.reply(400, {"error": "Invalid target"})
        if rc:
            self.reply(409, {"error": rc})
        else:
            self.reply(200, {"ok": True})

    def log_message(self, fmt, *args):
        if self.path != "/api/state":
            super().log_message(fmt, *args)


def main():
    bundled = getattr(sys, "frozen", False)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=0 if bundled else 8765)
    parser.add_argument("--no-browser", action="store_true", help="leave the browser closed")
    args = parser.parse_args()
    bench = Bench(HERE / "moban_core.dll" if bundled else None)
    index_path = HERE / "index.html" if bundled else HERE.parent / "main" / "index.html"
    page = index_path.read_text(encoding="utf-8")
    panel = (HERE / "panel.html").read_text(encoding="utf-8")
    with BenchServer(("127.0.0.1", args.port), Handler) as server:
        server.lock = Lock()
        server.bench = bench
        server.page = page.replace("</main>", panel + "</main>")
        url = f"http://127.0.0.1:{server.server_port}"
        print(f"MO companion simulator: {url}", flush=True)
        if bundled and not args.no_browser:
            print("Keep this window open while using the lab. Press Ctrl+C to quit.", flush=True)
            Thread(target=webbrowser.open, args=(url,), daemon=True).start()
        server.serve_forever(poll_interval=0.01)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
    except FileNotFoundError as error:
        if getattr(sys, "frozen", False):
            sys.exit(f"Extract the complete simulator archive and try again. {error}")
        sys.exit(f"Install CMake and a native C compiler, then run again. {error}")
