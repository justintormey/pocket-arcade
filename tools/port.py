"""Which USB port is the Pocket Arcade board: python3 tools/port.py [--running]
Other ESP32 boards on the Mac's USB are left alone. PORT=/dev/cu.x picks one by hand.
1. A port whose firmware answers like Pocket Arcade (no reset).
2. Not --running: a port whose chip is an ESP32-C6 (esptool resets the boards it asks)."""
import glob, os, re, subprocess, sys

CHIP = "ESP32-C6"


def ports():
    return sorted(glob.glob("/dev/cu.usbmodem*"))


def esptool():
    found = sorted(glob.glob(os.path.expanduser("~/Library/Arduino15/packages/esp32/tools/esptool_py/*/esptool")))
    if not found: sys.exit("esptool not found; install the esp32 core in arduino-cli")
    return found[-1]


def runs_pocket_arcade(port):
    from board import Board
    try:
        b = Board(port)
        try:
            b.write(b"i"); b.line(b"INFO v", timeout=1.5); return True
        finally: os.close(b.fd)
    except (OSError, TimeoutError): return False


def chip(port):
    try:
        out = subprocess.run([esptool(), "-p", port, "chip-id"], capture_output=True, text=True, timeout=30).stdout
    except subprocess.TimeoutExpired: return None
    m = re.search(r"Chip type:\s*(\S+)", out)
    return m and m.group(1)


def find(running=False):
    if os.environ.get("PORT"): return os.environ["PORT"]
    all_ports = ports()
    if not all_ports: sys.exit("No board on USB (no /dev/cu.usbmodem*)")
    for p in all_ports:
        if runs_pocket_arcade(p): return p
    if not running:
        chips = {p: chip(p) for p in all_ports}
        c6 = [p for p, c in chips.items() if c == CHIP]
        if len(c6) == 1: return c6[0]
        seen = ", ".join(f"{p} {c or '?'}" for p, c in chips.items())
        sys.exit(f"Found {len(c6)} {CHIP} boards ({seen}). Pick one: PORT=/dev/cu.x")
    sys.exit(f"No port answers like Pocket Arcade ({', '.join(all_ports)}). Pick one: PORT=/dev/cu.x")


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    print(find("--running" in sys.argv))
