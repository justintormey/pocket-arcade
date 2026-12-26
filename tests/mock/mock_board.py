#!/usr/bin/env python3
"""A pretend board for testing the app: the design.md protocol on localhost:8173.

  python3 mock_board.py [--port 8173]

Switches, by HTTP, so a UI test can use them while the app runs:
  /mock/reset                 start again, forget the log
  /mock/log                   every message so far, as JSON [[seconds, text], ...]
  /mock/set?score=1200&state=over    change the state and push it
  /mock/drop?for=4            hang up and refuse the app for 4 seconds
  /mock/mute?for=8            stay connected but say nothing
  /mock/rom?slow=1&error=Words&cut=1    next uploads: slow, refused, or cut off half way
"""
import base64, hashlib, json, struct, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

GAMES = {"gmenu": "menu", "gdoom": "doom", "gbricks": "bricks", "gsleigh": "sleigh", "ggb": "gb"}


class Board:
    def __init__(self):
        self.lock = threading.RLock()
        self.client = None
        self.reset()

    def reset(self):
        self.s = {"v": "0.2.2", "game": "menu", "state": "menu", "score": 0, "best": 0, "level": 1, "lines": 0,
                  "rom": "", "romMax": 1048576, "err": ""}
        self.log, self.t0, self.seen = [], time.time(), time.time()
        self.refuse_until = self.mute_until = 0
        self.rom, self.size, self.held = {}, 0, 0

    def note(self, m):
        self.log.append([round(time.time() - self.t0, 3), m])
        print(m, flush=True)

    def push(self):
        with self.lock:
            if self.client and time.time() > self.mute_until:
                try: self.client.say(json.dumps(self.s))
                except OSError: pass

    def message(self, m):
        self.seen = time.time()
        self.note(m)
        s = self.s
        if m in GAMES:
            g = GAMES[m]
            if g == "gb" and not s["rom"]: s["err"] = "There is no loaded game."
            else: s.update(game=g, state={"menu": "menu", "sleigh": "ready"}.get(g, "play"), score=0, lines=0, err="")
        elif m == "p" and s["state"] == "play": s["state"] = "pause"
        elif m[0] in "bm":
            down = int(m[1:], 16)
            new, self.held = down & ~self.held, down
            if m[0] == "b" and new & 9 and s["state"] in ("ready", "pause", "over"): s["state"] = "play"
        if m[0] != "t": self.push()

    def watch(self):
        while True:
            time.sleep(0.2)
            if self.s["state"] == "play" and time.time() - self.seen > 5:
                self.note("(phone gone)")
                self.held, self.s["state"] = 0, "pause"


board = Board()


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def log_message(self, *a): pass

    def reply(self, code, obj):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        u = urlparse(self.path)
        q = {k: v[0] for k, v in parse_qs(u.query).items()}
        now = time.time()
        if u.path == "/ws": return self.websocket()
        if u.path == "/mock/log": return self.reply(200, board.log)
        if u.path == "/mock/reset":
            board.reset()
            board.push()
        elif u.path == "/mock/set":
            board.s.update({k: int(v) if v.isdigit() and k != "rom" else v for k, v in q.items()})
            board.push()
        elif u.path == "/mock/drop":
            board.refuse_until = now + float(q.get("for", 3))
            with board.lock:
                if board.client: board.client.hang_up()
        elif u.path == "/mock/mute": board.mute_until = now + float(q.get("for", 8))
        elif u.path == "/mock/rom": board.rom = q
        else: return self.reply(404, {"ok": False})
        self.reply(200, {"ok": True, "state": board.s, "size": board.size})

    def do_POST(self):
        size, how = int(self.headers["Content-Length"]), board.rom
        self.close_connection = True
        board.note("POST " + self.path + " " + str(size))
        if board.s["game"] != "menu": return self.reply(409, {"ok": False, "err": "Go back to the menu first."})
        if how.get("error"):
            self.reply(400, {"ok": False, "err": how["error"]})
            self.wfile.flush()
            self.connection.settimeout(2)           # like the board: swallow the rest, or the answer gets lost
            try:
                while self.rfile.read1(4096): pass
            except OSError: pass
            return
        data = b""
        while len(data) < size:
            part = self.rfile.read(min(8192, size - len(data)))
            if not part or (how.get("cut") and len(data) > size / 2):
                board.note("(upload broke)")
                board.s["rom"] = ""
                board.push()
                return self.connection.close()
            data += part
            if how.get("slow"): time.sleep(0.1)
        board.size = len(data)
        board.s["rom"] = data[0x134:0x143].split(b"\0")[0].decode("latin1") or "Game"
        self.reply(200, {"ok": True, "rom": board.s["rom"]})
        board.push()

    # ---------- WebSocket ----------
    def websocket(self):
        if time.time() < board.refuse_until:
            self.close_connection = True
            return self.connection.close()
        key = self.headers["Sec-WebSocket-Key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", base64.b64encode(hashlib.sha1(key.encode()).digest()).decode())
        self.end_headers()
        with board.lock: old, board.client = board.client, self
        if old: old.hang_up()                       # the newest phone wins
        board.note("(open)")
        try:
            while True:
                op, m = self.hear()
                if op == 8: break
                if op == 1 and m: board.message(m.decode())
        except (OSError, struct.error): pass
        with board.lock:
            if board.client is self: board.client = None
        board.note("(closed)")
        self.close_connection = True

    def hear(self):
        a, b = struct.unpack("BB", self.rfile.read(2))
        n = b & 127
        if n == 126: n = struct.unpack(">H", self.rfile.read(2))[0]
        mask = self.rfile.read(4)
        return a & 15, bytes(c ^ mask[i % 4] for i, c in enumerate(self.rfile.read(n)))

    def say(self, text):
        d = text.encode()
        head = struct.pack("BB", 0x81, len(d)) if len(d) < 126 else struct.pack(">BBH", 0x81, 126, len(d))
        self.connection.sendall(head + d)

    def hang_up(self):
        try: self.connection.shutdown(2)
        except OSError: pass


if __name__ == "__main__":
    port = int(sys.argv[sys.argv.index("--port") + 1]) if "--port" in sys.argv else 8173
    threading.Thread(target=board.watch, daemon=True).start()
    ThreadingHTTPServer.allow_reuse_address = ThreadingHTTPServer.daemon_threads = True
    print(f"Pretend board on localhost:{port}", flush=True)
    ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
