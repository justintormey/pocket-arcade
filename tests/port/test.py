import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../tools"))
import port

S3, C6, C6B = "/dev/cu.usbmodem101", "/dev/cu.usbmodem1101", "/dev/cu.usbmodem2101"


def pick(chips, answering=(), running=False):
    """chips: port -> chip type, in the order the Mac lists them."""
    port.ports = lambda: list(chips)
    port.runs_pocket_arcade = lambda p: p in answering
    port.chip = lambda p: chips[p]
    try: return port.find(running)
    except SystemExit as e: return f"exit: {e.code}"


os.environ.pop("PORT", None)
cases = [
    ("the S3 listed first, the C6 second", pick({S3: "ESP32-S3", C6: "ESP32-C6"}), C6),
    ("the C6 not running Pocket Arcade yet", pick({S3: "ESP32-S3", C6: "ESP32-C6"}), C6),
    ("only the S3 on USB, flashing", pick({S3: "ESP32-S3"}).startswith("exit: Found 0"), True),
    ("only the S3 on USB, talking", pick({S3: "ESP32-S3"}, running=True).startswith("exit: No port"), True),
    ("talking finds the running board", pick({S3: "ESP32-S3", C6: "ESP32-C6"}, answering={C6}, running=True), C6),
    ("two C6 boards, one running it", pick({C6: "ESP32-C6", C6B: "ESP32-C6"}, answering={C6B}), C6B),
    ("two C6 boards, neither running it", pick({C6: "ESP32-C6", C6B: "ESP32-C6"}).startswith("exit: Found 2"), True),
]
os.environ["PORT"] = S3
cases.append(("PORT picks by hand", pick({S3: "ESP32-S3", C6: "ESP32-C6"}), S3))
bad = [(name, got, want) for name, got, want in cases if got != want]
for name, got, want in bad: print(f"FAIL {name}: got {got!r}, want {want!r}")
print(f"port: {len(cases) - len(bad)} of {len(cases)} pass")
sys.exit(1 if bad else 0)
