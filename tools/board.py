"""Talk to the board over USB: python3 tools/board.py step [step...]
i           info (fps since the last i)
'>TEXT'     protocol message, for example '>gbricks' or '>m2'; prints the answer
wN          wait N seconds, sending the phone's heartbeat
qN          wait N seconds in silence (after 5 s the board thinks the phone is gone)
s:FILE.png  picture of the screen, stretched like the board shows it
u:FILE      send a game
l           the board tests its own web server (from the menu)
L           the same with whole uploads; replaces the loaded game
log:N       print what the board says for N seconds
The port: tools/port.py finds it among other boards; PORT=/dev/cu.x picks one by hand.
Pad bits for b: 1 A  2 B  4 select  8 start  10 right  20 left  40 up  80 down
Doom bits for m: 1 use  2 fire  4 step left  8 step right  10 up  20 down  40 left  80 right  100 menu  200 map"""
import os, select, struct, sys, termios, time, tty, zlib

SECTOR = 4096


class Board:
    def __init__(self, port=None):
        if not port:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import port as finder; port = finder.find(running=True)
        self.fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(self.fd); termios.tcflush(self.fd, termios.TCIOFLUSH)
        self.buf = b""

    def write(self, data):
        while data: data = data[os.write(self.fd, data):]

    def fill(self, wait=0.2):
        if select.select([self.fd], [], [], wait)[0]: self.buf += os.read(self.fd, 65536)

    def line(self, start, timeout=6):
        """The next whole line that starts with `start`. Lines before it are dropped."""
        end = time.time() + timeout
        while time.time() < end:
            while b"\n" in self.buf:
                one, self.buf = self.buf.split(b"\n", 1)
                if one.lstrip(b"+\r").startswith(start): return one.lstrip(b"+\r").decode(errors="replace").strip()
            self.fill()
        raise TimeoutError(f"the board did not answer ({start!r}), last bytes {self.buf[-200:]!r}")

    def ask(self, msg):
        time.sleep(0.02); self.fill(0); self.buf = b""
        self.write(b">" + msg.encode() + b"\n")
        return None if msg.startswith("t") else self.line(b"<")[1:]

    def info(self):
        self.write(b"i"); return self.line(b"INFO v")

    def shot(self, timeout=8):
        """w, h, outW, palette (256 RGB565), pixels"""
        self.write(b"s")
        w, h, out = map(int, self.line(b"SHOT", timeout).split()[1:])
        n, end = 512 + w * h, time.time() + timeout
        while len(self.buf) < n and time.time() < end: self.fill()
        raw, self.buf = self.buf[:n], self.buf[n:]
        if len(raw) < n: raise TimeoutError(f"short picture: {len(raw)} of {n} bytes")
        return w, h, out, struct.unpack("<256H", raw[:512]), raw[512:]

    def upload(self, data, name="game.gb", progress=None):
        """Sends a ROM. Returns the board's JSON text."""
        self.fill(0); self.buf = b""
        self.write(f"U{len(data)} {name}\n".encode())
        for at in range(0, max(len(data), 1), SECTOR):
            self.write(data[at:at + SECTOR])
            if progress: progress(at)
            end = time.time() + 10
            while b"+" not in self.buf and b'"ok":' not in self.buf and time.time() < end: self.fill()
            if b'"ok":' in self.buf: break
            self.buf = self.buf.replace(b"+", b"", 1)
        return self.line(b'<{"ok":', 15)[1:]


def png(shot):
    """The 320x172 screen as PNG bytes."""
    w, h, out, pal, px = shot
    rgb = [bytes(((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31)) for c in pal]
    side = bytes(3 * ((320 - out) // 2))
    rows = b""
    for y in range(172):
        at = y * h // 172 * w
        rows += b"\0" + side + b"".join(rgb[px[at + x * w // out]] for x in range(out)) + bytes(3 * (320 - out) - len(side))
    ch = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return (b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", 320, 172, 8, 2, 0, 0, 0))
            + ch(b"IDAT", zlib.compress(rows)) + ch(b"IEND", b""))


def main(steps):
    if not steps: sys.exit(__doc__)
    b = Board()
    for a in steps:
        if a[0] == ">": print(b.ask(a[1:]))
        elif a == "i": print(b.info())
        elif a.startswith("s:"): open(a[2:], "wb").write(png(b.shot())); print("saved", a[2:])
        elif a.startswith("u:"): t = time.time(); print(b.upload(open(a[2:], "rb").read(), os.path.basename(a[2:])), f"{time.time() - t:.1f} s")
        elif a.startswith("log:"):
            end = time.time() + float(a[4:])
            while time.time() < end: b.fill()
            print(b.buf.decode(errors="replace")); b.buf = b""
        elif a in "lL":
            b.write(a.encode()); out = ""
            while "TEST end" not in out: b.fill(10); out = b.buf.decode(errors="replace")
            print(out); b.buf = b""
        elif a[0] == "w":
            end = time.time() + float(a[1:])
            while time.time() < end: b.ask("?"); time.sleep(max(0, min(1, end - time.time())))
        elif a[0] == "q": time.sleep(float(a[1:]))
        else: sys.exit(f"unknown step {a}\n{__doc__}")


if __name__ == "__main__": main(sys.argv[1:])
