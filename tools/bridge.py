"""Plays the real board over USB: the same /ws and /rom as on its Wi-Fi, on localhost:8172.
python3 tools/bridge.py [port]     then start the app with  -board localhost:8172
Extra: http://localhost:8172/shot.png is a picture of the screen."""
import base64, hashlib, json, os, queue, socketserver, struct, sys, threading, time
from urllib.parse import parse_qs, urlsplit
from board import SECTOR, Board, png

LIMIT = 8 << 20


class Link:
    """One thread reads the cable, everybody may write to it."""
    def __init__(self):
        self.board, self.out, self.busy = Board(), threading.Lock(), threading.Lock()   # busy: an upload or a picture
        self.replies, self.plus, self.shots = queue.Queue(), threading.Semaphore(0), queue.Queue()
        self.player, self.state = None, '{"v":"0.2.0","game":"menu","state":"menu","score":0,"best":0,"level":1,"lines":0,"rom":"","romMax":1048576,"err":""}'
        self.loading = False
        threading.Thread(target=self.read, daemon=True).start()

    def write(self, data):
        with self.out: self.board.write(data)

    def read(self):
        b = self.board
        try:
            while True:
                b.fill(1)
                while b.buf:
                    if b.buf[:1] == b"+": b.buf = b.buf[1:]; self.plus.release(); continue
                    if b"\n" not in b.buf: break
                    line, b.buf = b.buf.split(b"\n", 1)
                    self.line(line.strip().decode(errors="replace"))
        except OSError as e:
            print("The board is gone:", e, flush=True); os._exit(1)

    def line(self, s):
        if s.startswith('<{"ok"'): self.replies.put(s[1:])
        elif s.startswith("<{"):
            self.state = s[1:]
            if self.player: self.player.text(self.state)
        elif s.startswith("SHOT"):
            w, h, out = map(int, s.split()[1:])
            b, n, end = self.board, 512 + w * h, time.time() + 5
            while len(b.buf) < n and time.time() < end: b.fill()
            raw, b.buf = b.buf[:n], b.buf[n:]
            if len(raw) == n: self.shots.put((w, h, out, struct.unpack("<256H", raw[:512]), raw[512:]))
        elif s: print(s, flush=True)

    def upload(self, name, size, read):
        """read(n) gives the next bytes of the file. Returns the board's JSON."""
        with self.busy, self.out:
            while not self.replies.empty(): self.replies.get()
            while self.plus.acquire(blocking=False): pass
            self.loading = True
            try:
                self.board.write(f"U{size} {name}\n".encode())
                for at in range(0, size, SECTOR):
                    data = read(min(SECTOR, size - at))
                    if not data: break                              # the sender is gone: the board notices after 5 s
                    self.board.write(data)
                    end = time.time() + 10
                    while not self.plus.acquire(timeout=0.02) and self.replies.empty() and time.time() < end: pass
                    if not self.replies.empty(): break
                return self.replies.get(timeout=15)
            except queue.Empty: return '{"ok":false,"err":"The board did not answer."}'
            finally: self.loading = False

    def shot(self):
        with self.busy:
            while not self.shots.empty(): self.shots.get()
            self.write(b"s")
            return png(self.shots.get(timeout=8))


class Client(socketserver.StreamRequestHandler):
    def handle(self):
        what = self.rfile.readline().decode(errors="replace").split()
        if len(what) < 2: return
        head = {}
        while (l := self.rfile.readline().decode(errors="replace").strip()):
            k, _, v = l.partition(":"); head[k.lower()] = v.strip()
        url = urlsplit(what[1])
        if url.path == "/ws" and "sec-websocket-key" in head: self.ws(head["sec-websocket-key"])
        elif url.path == "/rom" and what[0] == "POST": self.rom(url, head)
        elif url.path == "/shot.png": self.answer("200 OK", "image/png", link.shot())
        else: self.answer("404 Not Found", "text/plain", b"Only /ws, /rom and /shot.png are here.\n")

    def answer(self, status, kind, body):
        self.wfile.write(f"HTTP/1.1 {status}\r\nContent-Type: {kind}\r\nContent-Length: {len(body)}\r\nConnection: close\r\n\r\n".encode() + body)

    def rom(self, url, head):
        size, name = int(head.get("content-length", 0)), parse_qs(url.query).get("name", ["game.gb"])[0]
        name = "".join(c for c in name if c.isprintable())[:60]
        if head.get("expect", "").lower() == "100-continue": self.wfile.write(b"HTTP/1.1 100 Continue\r\n\r\n")
        left = size
        def read(n):
            nonlocal left
            data = self.rfile.read(n); left -= len(data)
            return data
        r = link.upload(name, size, read)
        while left > 0 and size <= LIMIT and read(min(left, 65536)): pass   # let the app finish, or it never sees the answer
        ok = json.loads(r)["ok"]
        self.answer("200 OK" if ok else "409 Conflict" if "games list" in r else "400 Bad Request", "application/json", r.encode())

    def frame(self, op, data):
        size = bytes([len(data)]) if len(data) < 126 else b"\x7e" + struct.pack(">H", len(data))
        try:
            with self.lock: self.wfile.write(bytes([0x80 | op]) + size + data)
        except OSError: pass                                        # its own thread sees the end

    def text(self, s): self.frame(1, s.encode())

    def ws(self, key):
        accept = base64.b64encode(hashlib.sha1(key.encode() + b"258EAFA5-E914-47DA-95CA-C5AB0DC85B11").digest()).decode()
        self.wfile.write(f"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: {accept}\r\n\r\n".encode())
        self.lock, link.player = threading.Lock(), self             # the newest one plays
        print("phone connected", flush=True)
        try:
            while (h := self.rfile.read(2)) and len(h) == 2:
                op, n = h[0] & 15, h[1] & 127
                if n > 125: break                                   # no message is that long
                mask = self.rfile.read(4) if h[1] & 128 else bytes(4)
                data = bytes(c ^ mask[i % 4] for i, c in enumerate(self.rfile.read(n)))
                if op == 8: self.frame(8, data); break
                if op == 9: self.frame(10, data)
                if op == 1: self.message(data)
        except OSError: pass
        if link.player is self: link.player = None                  # the board pauses by itself after 5 s
        print("phone gone", flush=True)

    def message(self, data):
        if link.player is not self: self.text(json.dumps(json.loads(link.state) | {"err": "Another phone is playing."}))
        elif link.loading: self.text(link.state)                    # the cable is busy with the game file
        elif b"\n" not in data: link.write(b">" + data + b"\n")


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = daemon_threads = True


if __name__ == "__main__":
    link, port = Link(), int(sys.argv[1]) if len(sys.argv) > 1 else 8172
    print(f"ws://localhost:{port}/ws plays the board", flush=True)
    try: Server(("127.0.0.1", port), Client).serve_forever()
    except KeyboardInterrupt: pass
