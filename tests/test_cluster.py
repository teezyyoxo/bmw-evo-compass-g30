# SPDX-License-Identifier: MPL-2.0
"""The background service against a stand-in for NBT Manager's MOST bridge and
the instrument cluster's terminal: it measures the picture buffer, shows the
compass, follows the heading, gives way to another client and takes the
compass off when it ends."""

import os
from pathlib import Path
import re
import select
import signal
import socket
import struct
import subprocess
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
APP = Path(os.environ.get("NBT_COMPASS_APP", ROOT / "build/nbt-compass-host"))

SELF, CLUSTER, NAVIGATION = 0x2101, 0x0101, 0x2033
STATE, REGISTRY, MESSAGE, RESULT, SEND = 0x01, 0x02, 0x03, 0x04, 0x81
HEADER = struct.Struct("<BBBBHHBBHIIHH")


def message(src, dst, fblock, inst, fkt, op, data=b""):
    return HEADER.pack(1, MESSAGE, 0, op, src, dst, fblock, inst, fkt, 0, 0, len(data), 0) + data


class Bridge:
    """NBT Manager's end of NBT_MOST_FD, with a cluster that answers."""

    def __init__(self, sizes, answer=True):
        self.app_end, self.end = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        self.sizes, self.answer = sizes, answer
        self.calls, self.lock = [], threading.Lock()
        self.running = True
        self.thread = threading.Thread(target=self.run, daemon=True)

    def start(self):
        self.end.send(struct.pack("<BBBBBBHI", 1, STATE, 0, 0, 0, 0, 0, 0))  # detached first
        self.end.send(struct.pack("<BBBBBBHI", 1, STATE, 0, 0, 4, 0, SELF, 0))
        self.end.send(struct.pack("<BBBBI", 1, REGISTRY, 0, 0, 2) + struct.pack("<HH", 0x5000, 0x0100)
                      + struct.pack("<HH", CLUSTER, 0x8200))
        self.thread.start()

    def run(self):
        while self.running:
            ready, _, _ = select.select([self.end], [], [], 0.05)
            if not ready:
                continue
            try:
                record = self.end.recv(8192)
            except OSError:
                return
            (version, kind, _, op, src, dst, fblock, inst, fkt, _, request, length, _) = HEADER.unpack_from(record)
            data = record[24:24 + length]
            assert (version, kind, src, dst, fblock, inst, op) == (1, SEND, 0, 0, 0x82, 0, 6), record.hex()
            assert len(record) == 24 + length
            with self.lock:
                self.calls.append((time.monotonic(), fkt, data))
            self.end.send(struct.pack("<BBBBIB3x", 1, RESULT, 0, 0, request, 0))
            if not self.answer:
                continue
            handle = struct.unpack_from(">H", data)[0]
            if fkt == 0xC04:
                if handle in self.sizes:
                    reply = message(CLUSTER, SELF, 0x82, 0, fkt, 0xD, data + struct.pack(">HH", *self.sizes[handle]))
                else:
                    reply = message(CLUSTER, SELF, 0x82, 0, fkt, 0xF, b"\x06\x01")
            else:
                reply = message(CLUSTER, SELF, 0x82, 0, fkt, 0xD, data)
            self.end.send(reply)

    def taken(self):
        with self.lock:
            calls, self.calls = self.calls, []
        return calls

    def wait_for(self, predicate, timeout=10.0):
        """Calls up to and including the first one `predicate` accepts."""
        seen, deadline = [], time.monotonic() + timeout
        while time.monotonic() < deadline:
            for call in self.taken():
                seen.append(call)
                if predicate(call[1], call[2]):
                    return seen
            time.sleep(0.02)
        raise AssertionError("not sent; saw " + ", ".join(f"{f:03x}:{d.hex()}" for _, f, d in seen[-40:]))

    def close(self):
        self.running = False
        self.thread.join(timeout=2)
        self.end.close()
        self.app_end.close()


def text16(handle, text):
    return struct.pack(">H", handle) + b"\x00" + text.encode("utf-16-be") + b"\x00\x00"


@unittest.skipUnless(os.access(APP, os.X_OK), f"{APP} not built")
class ServiceTest(unittest.TestCase):
    def launch(self, bridge, **settings):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        env = {k: v for k, v in os.environ.items() if not k.startswith("NBT_")}
        if "NBT_LANGUAGE" in os.environ:
            env["NBT_LANGUAGE"] = os.environ["NBT_LANGUAGE"]
        env.update({"NBT_LAUNCH": "user", "NBT_ROLE": "service", "NBT_DATA_DIR": self.tmp.name,
                    "NBT_BRIDGE_CAPS": "service,most,live-settings", "NBT_MOST_FD": str(bridge.app_end.fileno())})
        env.update({"NBT_SETTING_" + k.upper(): v for k, v in settings.items()})
        self.log = open(Path(self.tmp.name) / "log", "w+")
        self.addCleanup(self.log.close)
        proc = subprocess.Popen([str(APP)], stdout=subprocess.DEVNULL, stderr=self.log, env=env,
                                pass_fds=(bridge.app_end.fileno(),))
        self.addCleanup(lambda: proc.poll() is None and proc.kill())
        self.addCleanup(bridge.close)
        bridge.start()
        return proc

    def logged(self):
        self.log.flush()
        return Path(self.log.name).read_text()

    def test_it_shows_the_compass_follows_the_heading_and_cleans_up(self):
        bridge = Bridge({5: (176, 126), 6: (176, 126), 9: (184, 17)})
        proc = self.launch(bridge, scan="on", ring="off", style="needle", labels="zh")
        # The panel on, then the first picture: its swap from buffer 6 to 5.
        seen = bridge.wait_for(lambda f, d: f == 0x20E)
        calls = [(f, d) for _, f, d in seen]
        self.assertEqual(sum(1 for f, _ in calls if f == 0xC04), 64)  # the key handles and the scan
        self.assertIn((0x204, bytes([0, 1, 1])), calls)
        self.assertIn((0x210, text16(2, "指南针")), calls)  # no heading yet
        self.assertIn((0x210, text16(3, "---")), calls)
        self.assertEqual(calls[-1], (0x20E, bytes([0, 6, 0, 5])))
        polygons = [d for f, d in calls if f == 0x21D]
        self.assertEqual(len(polygons), 10)
        for index, data in enumerate(polygons):
            handle, item, kind, count = struct.unpack_from(">HHBB", data)
            self.assertEqual((handle, item, kind), (5, index, 3))
            self.assertEqual(len(data), 6 + 4 * count)
            for x, y in struct.iter_unpack(">hh", data[6:]):
                self.assertTrue(68 <= x <= 172 and 18 <= y <= 122, (x, y))  # the cluster's field
        # The needle points up (north ahead): its tip is the second polygon's first point.
        tip = struct.unpack_from(">hh", polygons[1], 6)
        self.assertEqual(tip, (120, 30))
        self.assertIn("layout classic, picture buffer 176x126", self.logged())

        # The car turns east: the pictures step there, the texts follow.
        bridge.end.send(message(0x203F, 0xFFFF, 0xCD, 1, 0x203, 0xC, bytes([192, 0x80, 0, 0, 0, 0x80, 0])))
        seen = bridge.wait_for(lambda f, d: (f, d) == (0x210, text16(3, "090")))
        calls = [(f, d) for _, f, d in seen]
        self.assertIn((0x210, text16(2, "东")), calls)
        self.assertIn((0x210, text16(4, "E")), calls)
        self.assertGreaterEqual(sum(1 for f, _ in calls if f == 0x20E), 3)  # 15 degrees a picture, then the rest
        report = (Path(self.tmp.name) / "report").read_text().split()
        self.assertEqual(report[1:6], ["drawing", "classic", "176", "126", str(CLUSTER)])
        self.assertEqual(report[14:], ["05-06:176x126", "09:184x17"])
        time.sleep(0.6)
        bridge.taken()

        # The navigation draws: silence.
        bridge.end.send(message(NAVIGATION, CLUSTER, 0x82, 0, 0x21D, 6, bytes([0, 5, 0, 0, 3, 1, 0, 1, 0, 1])))
        time.sleep(0.2)
        bridge.taken()
        bridge.end.send(message(0x203F, 0xFFFF, 0xCD, 1, 0x203, 0xC, bytes([64, 0x80, 0, 0, 0, 0x80, 0])))
        time.sleep(1.5)
        self.assertEqual(bridge.taken(), [])
        self.assertIn("another client draws on the cluster", self.logged())

        proc.send_signal(signal.SIGTERM)
        self.assertEqual(proc.wait(timeout=10), 0, self.logged())
        self.assertEqual(bridge.taken(), [])  # nothing of ours was left to take off
        self.assertFalse((Path(self.tmp.name) / "report").exists())
        self.assertEqual((Path(self.tmp.name) / "heading").read_text(), "90\n")

    def test_the_end_takes_the_compass_off(self):
        bridge = Bridge({5: (126, 77)})
        proc = self.launch(bridge, scan="off", labels="en", demo="on")
        seen = bridge.wait_for(lambda f, d: f == 0x20E)
        self.assertEqual(sum(1 for _, f, _ in seen if f == 0xC04), 4)
        self.assertIn("compass at 60,40 radius 25", self.logged())
        bridge.wait_for(lambda f, d: f == 0x20E)  # the demo turns it
        proc.send_signal(signal.SIGTERM)
        self.assertEqual(proc.wait(timeout=10), 0, self.logged())
        time.sleep(0.2)
        calls = [(f, d) for _, f, d in bridge.taken()]
        self.assertEqual(calls[-1], (0x204, bytes([0, 1, 0])))  # the panel off, last
        self.assertIn((0x220, bytes([0, 5])), calls)
        self.assertIn((0x220, bytes([0, 6])), calls)
        self.assertIn((0x210, text16(2, "")), calls)

    def test_a_silent_cluster_gets_nothing_drawn(self):
        bridge = Bridge({}, answer=False)
        proc = self.launch(bridge, scan="off")
        time.sleep(2.5)
        calls = bridge.taken()
        self.assertTrue(calls and all(f == 0xC04 for _, f, _ in calls), calls)
        self.assertIn("the cluster gave no picture size", self.logged())
        proc.send_signal(signal.SIGTERM)
        self.assertEqual(proc.wait(timeout=10), 0, self.logged())
        self.assertEqual(bridge.taken(), [])

    def test_the_plane_layout_uses_its_handles(self):
        bridge = Bridge({0x1F: (221, 158), 0x20: (221, 158)})
        self.launch(bridge, scan="off", labels="en")
        seen = bridge.wait_for(lambda f, d: f == 0x20E)
        calls = [(f, d) for _, f, d in seen]
        self.assertIn((0x204, bytes([0, 0x17, 1])), calls)
        self.assertIn((0x210, bytes([0, 0x1A, 1]) + b"\x00"), calls)  # the top line stays empty
        self.assertIn((0x210, bytes([0, 0x1B, 1]) + b"---\x00"), calls)  # top right: no direction yet
        self.assertIn((0x210, bytes([0, 0x1C, 1]) + b"\x00"), calls)
        self.assertEqual(calls[-1], (0x20E, bytes([0, 0x20, 0, 0x1F])))
        picture = calls[calls.index((0x220, bytes([0, 0x20]))) + 3:]  # after both buffers were emptied and shown
        # The ring: a filled disc of 72 points, then the black face with its 12
        # ticks cut in. No lines (no line width).
        self.assertNotIn(0x219, [f for f, _ in picture])
        self.assertEqual(picture[:4], [
            (0x21B, bytes([0, 0x1F, 4])), (0x21D, picture[1][1]),
            (0x21B, bytes([0, 0x1F, 9])), (0x21D, picture[3][1])])
        self.assertEqual([struct.unpack_from(">BB", picture[i][1], 4) for i in (1, 3)], [(3, 72), (3, 92)])
        self.assertEqual(picture[1][1][6:10], struct.pack(">hh", 110, 2))  # the ring's top: 77 pixels up
        # North in the accent colour, then E S W and "---" in the main one: no chevron without a heading.
        self.assertEqual(picture[4], (0x21B, bytes([0, 0x1F, 11])))
        fills = [d for f, d in picture if f == 0x21D]
        self.assertEqual(len(fills), 2 + 1 + 3 + 3)
        self.assertEqual([struct.unpack_from(">HHB", d)[1:] for d in fills], [(i, 3) for i in range(len(fills))])
        self.assertEqual(picture.count((0x21B, bytes([0, 0x1F, 9]))), 1)
        for f, data in picture:
            if f == 0x21D:
                for x, y in struct.iter_unpack(">hh", data[6:]):
                    self.assertTrue(0 <= x <= 220 and 0 <= y <= 157, (x, y))  # inside the 221 x 158 plane

    def heading_east(self, **settings):
        """The calls once the car faces east and the pictures have stepped there
        (15 degrees a picture), and the last picture's filled shapes."""
        bridge = Bridge({0x1F: (221, 158), 0x20: (221, 158)})
        self.launch(bridge, scan="off", **settings)
        bridge.wait_for(lambda f, d: f == 0x20E)
        time.sleep(0.5)
        bridge.taken()
        bridge.end.send(message(0x203F, 0xFFFF, 0xCD, 1, 0x203, 0xC, bytes([192, 0x80, 0, 0, 0, 0x80, 0])))
        time.sleep(5)
        calls = [(f, d) for _, f, d in bridge.taken()]
        self.assertGreaterEqual(sum(1 for f, _ in calls if f == 0x20E), 6)  # 15, 30 ... 90
        # A picture ends with the swap and the old buffer emptied: the last
        # one lies between the last two 0x220.
        ends = [i for i, (f, _) in enumerate(calls) if f == 0x220]
        return calls, [d for f, d in calls[ends[-2]:ends[-1]] if f == 0x21D and struct.unpack_from(">B", d, 4)[0] == 3]

    def test_north_up_turns_the_chevron(self):
        calls, fills = self.heading_east(labels="zh")
        chevrons = [d for d in fills if struct.unpack_from(">B", d, 5)[0] == 4]
        self.assertEqual(chevrons[0][6:10], struct.pack(">hh", 187, 79))  # its tip right of the ring: east
        # 北 stays at the top (its first point as drawn for north up), the direction goes top right.
        self.assertEqual(fills[2][6:10], struct.pack(">hh", 98, 36))
        self.assertIn((0x210, bytes([0, 0x1B, 0]) + "东".encode("utf-16-be") + b"\x00\x00"), calls)
        # The ring and face, 北东南西 (17 pieces: 西's holes cut open), the chevron, 0 9 0 (each glyph with
        # a hole in two pieces), and black only for the face.
        self.assertEqual(len(fills), 2 + 17 + 1 + 6 + 1)
        self.assertEqual(calls.count((0x21B, bytes([0, 0x20, 9]))) + calls.count((0x21B, bytes([0, 0x1F, 9]))),
                         sum(1 for f, d in calls if f == 0x20E))

    def test_heading_up_turns_the_ring(self):
        calls, fills = self.heading_east(labels="en", orientation="heading")
        chevrons = [d for d in fills if struct.unpack_from(">B", d, 5)[0] == 4 and d[6:10] == struct.pack(">hh", 110, 2)]
        self.assertEqual(len(chevrons), 1)  # at the top, pointing up
        self.assertIn((0x210, bytes([0, 0x1B, 1]) + b"E\x00"), calls)
        self.assertEqual(len(fills), 2 + 4 + 1 + 7)  # 0 9 0 in seven pieces

    def test_the_needle_style_on_the_plane(self):
        bridge = Bridge({0x1F: (221, 158), 0x20: (221, 158)})
        self.launch(bridge, scan="off", labels="en", style="needle", ring="2")
        seen = bridge.wait_for(lambda f, d: f == 0x20E)
        calls = [(f, d) for _, f, d in seen]
        self.assertIn((0x210, bytes([0, 0x1A, 1]) + b"Compass\x00"), calls)
        self.assertIn("compass at 110,82 radius 70", self.logged())
        self.assertIn((0x219, bytes([0, 0x1F, 2])), calls)
        shapes = [d for f, d in calls if f == 0x21D]
        self.assertEqual([struct.unpack_from(">HHBB", d) for d in shapes],
                         [(0x1F, 0, 2, 73), (0x1F, 1, 3, 3), (0x1F, 2, 3, 3), (0x1F, 3, 3, 3), (0x1F, 4, 3, 3)])

    def dial_polygons(self, **settings):
        bridge = Bridge({0x1F: (221, 158), 0x20: (221, 158)})
        self.launch(bridge, scan="off", **settings)
        seen = bridge.wait_for(lambda f, d: f == 0x20E)
        calls = [(f, d) for _, f, d in seen]
        picture = calls[calls.index((0x220, bytes([0, 0x20]))) + 3:]
        return [d for f, d in picture if f == 0x21D]

    def test_the_dial_follows_the_language(self):
        """No heading yet: the ring and the face (2 polygons), 北 东 南 西 (17
        pieces: 西's holes cut open) or N E S W (4), and --- in the middle."""
        self.assertEqual(len(self.dial_polygons(labels="zh")), 2 + 17 + 3)
        self.assertEqual(len(self.dial_polygons(labels="en")), 2 + 4 + 3)

    def test_auto_labels_take_the_managers_language(self):
        os.environ["NBT_LANGUAGE"] = "zh"
        try:
            self.assertEqual(len(self.dial_polygons(labels="auto")), 22)
        finally:
            del os.environ["NBT_LANGUAGE"]
        self.assertEqual(len(self.dial_polygons(labels="auto")), 9)  # English without one

if __name__ == "__main__":
    unittest.main()
