import base64
import json
import os
import sys
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))
from music import MusicPlayer, PACKET


class TestMusic(unittest.TestCase):
    def setUp(self):
        self.player = MusicPlayer()
        self.serial = Mock(connected=True, last_rx_ack={"evt": "rx_ok", "music": False})
        self.clock = patch("music.time.monotonic", return_value=10)
        self.now = self.clock.start()
        self.addCleanup(self.clock.stop)

    def send(self):
        self.player.tick(self.serial)
        return self.serial.send_frame.call_args.args[0]

    def ack(self, frame, queued=1024):
        self.player.event({"evt": "music_ack", "id": frame["id"], "next": frame["seq"] + 1, "queued": queued})

    def test_backpressure_probe_and_short_final_packet(self):
        p = self.player
        p.load(bytes(PACKET * 2) + b"\x05\x00", "test")
        p.control("play")
        first = self.send()
        self.assertFalse(first["last"])
        self.assertLess(len(json.dumps(first)), 4096)
        self.send()
        self.assertEqual(self.serial.send_frame.call_count, 1)
        self.now.return_value += .025
        self.assertEqual(self.send()["cmd"], "pcm_poll")
        self.ack(first)
        last = self.send()
        self.assertTrue(last["last"])
        self.assertEqual(base64.b64decode(last["data"]), b"\x05\x00" + bytes(PACKET*2 - 2))
        self.ack(first)
        self.assertTrue(p.pending)
        self.ack(last)
        p.event({"evt": "music_done", "id": last["id"], "result": "tx_complete", "pa_off": True})
        self.assertEqual(p.status()["state"], "ended")
        self.assertEqual(p.status()["position"], p.status()["duration"])

    def test_pause_resume_stale_events_and_clear(self):
        p = self.player
        p.load(bytes(64000), "test")
        p.control("play")
        for i in range(10):
            first = self.send()
            self.ack(first)
        p.control("pause")
        self.assertGreater(p.status()["position"], 0)
        p.control("play")
        self.assertEqual(self.send()["cmd"], "pcm_stop")
        new = self.send()
        self.assertNotEqual(first["id"], new["id"])
        p.event({"evt": "music_done", "id": first["id"], "result": "stopped"})
        self.assertEqual(p.status()["state"], "playing")
        p.control("stop")
        self.assertEqual(self.send()["id"], new["id"])
        self.assertEqual(p.status()["duration"], 0)

    def test_usb_three_packet_window_and_cumulative_ack(self):
        self.serial.last_rx_ack.update(via='usb',pcm_slots=32)
        p=self.player
        p.load(bytes(64000),"test")
        p.control("play")
        frames=[self.send() for _ in range(3)]
        self.assertEqual([f["seq"] for f in frames],[0,1,2])
        self.send()
        self.assertEqual(self.serial.send_frame.call_count,3)
        self.ack(frames[2],queued=26*PACKET)
        self.ack(frames[0])
        self.assertEqual(p.seq,3)
        self.assertFalse(p.pending)
        self.send()
        self.assertEqual(self.serial.send_frame.call_count,3)
        self.now.return_value+=.04
        self.assertEqual(self.send()["seq"],3)

    def test_invalid_pcm_and_timeout(self):
        p = self.player
        for data in (b"", b"x"):
            with self.assertRaises(ValueError):
                p.load(data, "test")
        p.load(bytes(2048), "test")
        p.control("play")
        self.send()
        self.now.return_value += 2
        p.tick(self.serial)
        self.assertEqual(p.status()["state"], "error")
        self.assertEqual(self.send()["cmd"], "pcm_stop")
