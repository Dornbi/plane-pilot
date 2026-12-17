#!/usr/bin/env python3
"""Record frames of a .prg from VICE, one per stop at a symbol.

    tools/vice_record.py <prg> <lbl> <symbol>[,<symbol>...] <skip> <frames> <outdir>

Runs <prg> in x64sc (warp, autostarted, as tools/vice_shot.sh does) with the
binary monitor on, sets an exec checkpoint at each <symbol> from oscar64's
<lbl> file, and each time one is hit takes the frame VICE has drawn: the first
<skip> hits are passed over, the next <frames> are written to <outdir> as
frame00000.png and on, 384x272 like vice_shot.sh's screenshots, so
tools/shot_crt.py takes them as they are. Then VICE is told to quit.

Symbols that run once a frame make a clip at the PAL frame rate, 50 a second.
ppilot's and fpilot's flight has _gfx_switch_to_terrain, the raster interrupt
at line 251, after the last line of the viewport; the menu, help, map and
debrief, which run with the interrupts off, pace themselves on gfx_wait_vsync.
The emulation is deterministic, so the same build and arguments make the same
frames.

VICE_RECORD_EVERY=n keeps only every nth of the <frames>, still numbered by
hit, for looking through a long run quickly.

No sound: the binary monitor has no way to it. See docs/emulator.md.
"""

import os
import shutil
import socket
import struct
import subprocess
import sys
import time

from PIL import Image

# Where vice_shot.sh's 384x272 frame sits on VICE's canvas, by the 320x200
# screen inside it: tools/shot_crt.py's SCREEN_X/Y.
FRAME_W, FRAME_H = 384, 272
SCREEN_X, SCREEN_Y = 32, 35

STX, API = 0x02, 0x02
CMD_MEMORY_GET = 0x01
CMD_CHECKPOINT_SET = 0x12
CMD_DISPLAY_GET = 0x84
CMD_PALETTE_GET = 0x91
CMD_EXIT = 0xAA
CMD_QUIT = 0xBB
RESP_CHECKPOINT = 0x11
EVENT_ID = 0xFFFFFFFF


class Monitor:
    def __init__(self, port):
        deadline = time.time() + 30
        while True:
            try:
                self.sock = socket.create_connection(("127.0.0.1", port))
                break
            except OSError:
                if time.time() > deadline:
                    raise
                time.sleep(0.2)
        self.next_id = 1
        self.hit = False

    def _recv(self, n):
        buf = b""
        while len(buf) < n:
            chunk = self.sock.recv(n - len(buf))
            if not chunk:
                raise EOFError("VICE closed the monitor connection")
            buf += chunk
        return buf

    def read(self):
        stx, api, length, rtype, err, rid = struct.unpack("<BBIBBI", self._recv(12))
        if stx != STX:
            raise ValueError("bad response start byte %02x" % stx)
        body = self._recv(length)
        # VICE stops, and says so, for every command it is sent as well; only
        # a checkpoint's own event, unasked, means the checkpoint was hit.
        if rtype == RESP_CHECKPOINT and rid == EVENT_ID:
            self.hit = True
        return rtype, err, rid, body

    def call(self, cmd, body=b""):
        rid = self.next_id
        self.next_id += 1
        self.sock.sendall(struct.pack("<BBIIB", STX, API, len(body), rid, cmd) + body)
        while True:
            rtype, err, got, rbody = self.read()
            if got == rid:
                if err:
                    raise RuntimeError("command %02x failed: error %02x" % (cmd, err))
                return rbody

    def wait_hit(self):
        while not self.hit:
            self.read()
        self.hit = False


def symbol_address(lbl, name):
    with open(lbl) as f:
        for line in f:
            parts = line.split()
            if len(parts) == 3 and parts[2].lstrip(".") == name:
                return int(parts[1], 16)
    raise KeyError("%s not in %s" % (name, lbl))


def vice_command():
    nofocus = os.path.expanduser("~/.local/vice-nofocus/bin/x64sc")
    if os.access(nofocus, os.X_OK):
        return nofocus
    found = shutil.which("x64sc")
    if not found:
        sys.exit("vice_record: x64sc not on PATH")
    return found


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def main():
    if len(sys.argv) != 7:
        sys.exit(__doc__)
    prg, lbl, symbols, skip, frames, outdir = sys.argv[1:]
    skip, frames = int(skip), int(frames)
    every = int(os.environ.get("VICE_RECORD_EVERY", "1"))
    addrs = [symbol_address(lbl, s) for s in symbols.split(",")]
    os.makedirs(outdir, exist_ok=True)
    # VICE_RECORD_PEEK=symbol:bytes[,...] logs those bytes of memory, in hex,
    # with every frame written, to peek.txt beside the frames: a tally the
    # screen does not show, for choosing a stretch.
    peeks = []
    for item in filter(None, os.environ.get("VICE_RECORD_PEEK", "").split(",")):
        name, size = item.split(":")
        peeks.append((name, symbol_address(lbl, name), int(size)))
    peek_log = open(os.path.join(outdir, "peek.txt"), "w") if peeks else None

    port = free_port()
    args = [vice_command(), "-default", "-warp", "-autostartprgmode", "1",
            "-jamaction", "1", "-binarymonitor", "-binarymonitoraddress",
            "ip4://127.0.0.1:%d" % port, "-autostart", prg]
    vice = subprocess.Popen(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        mon = Monitor(port)
        # Exec, stop when hit, enabled, not temporary.
        for addr in addrs:
            mon.call(CMD_CHECKPOINT_SET, struct.pack("<HHBBBB", addr, addr, 1, 1, 4, 0))
        # A run that never gets there - autostart that did not take leaves
        # VICE at the BASIC prompt - is a timeout rather than a hang.
        mon.sock.settimeout(120)
        mon.call(CMD_EXIT)

        palette = None
        hits = 0
        written = 0
        while hits < skip + frames:
            mon.wait_hit()
            hits += 1
            if hits > skip and (hits - skip - 1) % every == 0:
                if palette is None:
                    body = mon.call(CMD_PALETTE_GET, b"\x01")
                    (count,) = struct.unpack_from("<H", body)
                    palette, pos = [], 2
                    for _ in range(count):
                        size = body[pos]
                        palette += list(body[pos + 1:pos + 4])
                        pos += 1 + size
                body = mon.call(CMD_DISPLAY_GET, b"\x01\x00")
                (fields,) = struct.unpack_from("<I", body)
                dw, dh, ox, oy, iw, ih, bpp = struct.unpack_from("<HHHHHHB", body, 4)
                (blen,) = struct.unpack_from("<I", body, 4 + fields)
                # VICE sends 4 bytes fewer than the buffer length it gives (in
                # the build tools/vice_nofocus.sh installs, at least): the last
                # pixels, in the bottom right corner of the border, well outside
                # the crop below.
                pixels = body[8 + fields:8 + fields + blen]
                pixels += bytes(dw * dh - len(pixels))
                im = Image.frombytes("P", (dw, dh), pixels)
                im.putpalette(palette)
                # The inner area is the 320x200 screen, at (ox, oy) on VICE's
                # whole canvas; vice_shot.sh's frame has it at SCREEN_X/Y.
                x0, y0 = ox - SCREEN_X, oy - SCREEN_Y
                im.crop((x0, y0, x0 + FRAME_W, y0 + FRAME_H)).save(
                    os.path.join(outdir, "frame%05d.png" % (hits - skip - 1)))
                written += 1
                if peek_log:
                    vals = []
                    for name, addr, size in peeks:
                        body = mon.call(CMD_MEMORY_GET, struct.pack(
                            "<BHHBH", 0, addr, addr + size - 1, 0, 0))
                        vals.append("%s=%s" % (name, body[2:2 + size].hex()))
                    peek_log.write("%05d %s\n" % (hits - skip - 1, " ".join(vals)))
            mon.call(CMD_EXIT)
        mon.call(CMD_QUIT)
    finally:
        try:
            vice.wait(timeout=10)
        except subprocess.TimeoutExpired:
            vice.terminate()
            vice.wait()
    print("wrote %d frames to %s" % (written, outdir))


if __name__ == "__main__":
    main()
