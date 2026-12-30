#!/usr/bin/env python3
"""latency.py PUSHES [STICK]: how long the picture takes to follow the stick, in the running test container.

Run inside the container (python3 -I). Pushes the scripted pad's stick at random moments and watches
part of the display for the first change that is larger than what the scene shows by itself. Prints the
milliseconds from the push to the picture, and their middle. Rico has to stand still, on the ground, in a quiet place.
"""
import ctypes, os, random, sys, time

X = ctypes.CDLL("libX11.so.6")
class XImage(ctypes.Structure):
    _fields_ = [("width", ctypes.c_int), ("height", ctypes.c_int), ("xoffset", ctypes.c_int),
                ("format", ctypes.c_int), ("data", ctypes.POINTER(ctypes.c_ubyte))]
X.XOpenDisplay.restype = ctypes.c_void_p
X.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
X.XDefaultRootWindow.restype = ctypes.c_ulong
X.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int, ctypes.c_uint,
                        ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
X.XGetImage.restype = ctypes.POINTER(XImage)
X.XDestroyImage.argtypes = [ctypes.POINTER(XImage)]
display = X.XOpenDisplay(b":9")
root = X.XDefaultRootWindow(display)
W, H = 1000, 2
ROWS = (250, 330, 420)

def look():
    """A few rows of the picture, every fourth pixel's green."""
    out = b""
    for y in ROWS:
        image = X.XGetImage(display, root, 140, y, W, H, 0xFFFFFFFF, 2)
        out += ctypes.string_at(image.contents.data, W * 4)[1::16]
        X.XDestroyImage(image)
    return out

def apart(a, b):
    return sum(abs(x - y) for x, y in zip(a, b)) / len(a)

pushes, stick = int(sys.argv[1]), sys.argv[2] if len(sys.argv) > 2 else "look-right"
script = os.environ["JC2_INPUT"]
def pad(*lines):
    with open(script + ".tmp", "w") as f:
        f.write("\n".join(lines) + "\n")
    os.rename(script + ".tmp", script)

if stick == "flash":  # the display alone: a picture of other memory, see linux-app/latency_probe.cpp
    for n in range(pushes):
        time.sleep(0.7 + random.random() * 0.1)
        last = look()
        open("/work/run/flash", "w").close()
        until = time.monotonic() + 1
        while time.monotonic() < until:
            now = look()
            if apart(last, now) > 12:
                print(f"flash at {time.monotonic() * 1000:.1f}", flush=True)
                break
            last = now
            time.sleep(0.001)
    sys.exit()

found = []
for n in range(pushes):
    time.sleep(1.2 + random.random() * 0.1)
    # What the scene does by itself between two pictures.
    last, noise, until = look(), 0.0, time.monotonic() + 0.5
    while time.monotonic() < until:
        now = look()
        noise = max(noise, apart(last, now))
        last = now
        time.sleep(0.002)
    go = script + ".at"
    if os.path.exists(go):
        os.remove(go)
    pad(f"stamp {go}", f"{'look-left' if stick == 'look-right' and n % 2 else stick} 0.3")
    seen, until = None, time.monotonic() + 1
    while time.monotonic() < until and seen is None:
        now = look()
        at = time.monotonic()
        if os.path.exists(go) and apart(last, now) > max(noise * 1.6, 0.6):
            seen = at
        last = now
        time.sleep(0.001)
    pushed = float(open(go).read()) / 1000
    if seen:
        found.append((seen - pushed) * 1000)
    print(f"push {n} at {pushed * 1000:.1f} picture {(seen or 0) * 1000:.1f}: scene {noise:.2f}, picture after {(seen - pushed) * 1000 if seen else float('nan'):.1f} ms", flush=True)
found.sort()
if found:
    print(f"middle {found[len(found) // 2]:.1f} ms of {len(found)}, from {found[0]:.1f} to {found[-1]:.1f}, "
          f"mean {sum(found) / len(found):.1f}")
