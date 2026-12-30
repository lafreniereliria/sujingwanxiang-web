import base64
import concurrent.futures
import json
import ssl
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

from websockets.exceptions import InvalidStatus
from websockets.sync.client import connect

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from wireless import DeviceLink, identity


class WirelessTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.home = Path(directory.name)
        self.event = threading.Event()
        self.device = DeviceLink(lambda evt: self.event.set())
        self.device.usb = Mock(connected=True)
        self.w = self.device.wifi
        self.w.start(self.home, "127.0.0.1", 0)
        self.addCleanup(self.w.server.shutdown)
        self.url = "wss://127.0.0.1:%d/pet" % self.w.server.socket.getsockname()[1]
        self.tls = ssl.create_default_context(cadata=self.w.cert)
        self.tls.maximum_version = ssl.TLSVersion.TLSv1_2

    def client(self, token):
        return connect(self.url, ssl=self.tls, server_hostname="agentpet.local", proxy=None,
                       additional_headers={"Authorization": "Bearer " + token}, open_timeout=2)

    def until(self, condition):
        end = time.monotonic() + 2
        while not condition():
            self.assertLess(time.monotonic(), end)
            self.event.wait(0.005)

    def test_authenticated_duplex_and_fallback(self):
        self.assertEqual(self.w.token, identity(self.home)[2])
        with self.assertRaises(InvalidStatus):
            self.client("not-paired")
        self.assertIs(self.device.link, self.device.usb)
        with self.client(self.w.token) as ws:
            self.until(self.w.active)
            self.assertTrue(self.device.send_frame({"time_str": "12:00", "mood": "idle"}))
            self.assertEqual(json.loads(ws.recv(timeout=1))["mood"], "idle")
            ws.send('{"evt":"rx_ok","via":"wifi","music":false}')
            self.until(lambda: self.w.rx_ok_count == 1)
            self.assertEqual(self.device.status()["transport"], "wifi")
            self.assertTrue(self.device.send_frame({"cmd": "pcm", "data": "x" * 2732}))
            self.assertEqual(json.loads(ws.recv(timeout=1))["cmd"], "pcm")
            ws.send('{"evt":"music_ack","next":1}')
            self.assertTrue(self.event.wait(1))
            self.device.usb.send_frame.assert_not_called()
        self.until(lambda: self.device.link is self.device.usb)
        self.device.send_frame({"time_str": "12:01"})
        self.device.usb.send_frame.assert_called_once()

    def test_address_hint_is_usb_only_and_respects_frame_budget(self):
        self.device.mac_ip = "192.0.2.84"
        frame = {"mood": "idle"}
        self.device.send_frame(frame)
        self.device.usb.send_frame.assert_called_with({**frame, "mac_ip": self.device.mac_ip})
        self.assertNotIn("mac_ip", frame)
        full = {**frame, "text": "测" * 1355}
        self.device.send_frame(full)
        self.device.usb.send_frame.assert_called_with(full)
        with self.client(self.w.token) as ws:
            self.until(self.w.active)
            self.assertTrue(self.device.send_frame(frame))
            self.assertEqual(json.loads(ws.recv(timeout=1)), frame)

    def test_usb_pair_only(self):
        with patch("wireless.mac_hint", return_value="mac"):
            self.device.provision("test", "private-test", "192.168.1.4")
            frame = self.device.usb.send_frame.call_args.args[0]
            self.assertEqual(frame["cert"], self.w.cert)
            self.assertEqual(frame["token"], self.w.token)
            self.assertLess(len(json.dumps(frame)), 4096)
            self.assertNotIn("private-test", str(self.w.status()))
            self.assertNotIn(self.w.token, str(self.w.status()))
            with self.assertRaises(ValueError):
                self.device.provision("test", "short")
            self.device.usb.ensure_connected.return_value = False
            with self.assertRaises(ValueError):
                self.device.provision("test", "private-test")

    def test_scan_is_scoped_and_deduplicated(self):
        def respond(frame):
            self.assertEqual(frame["cmd"], "wifi_scan")
            tag = frame["id"]
            self.device._event({"evt": "wifi_scan", "id": tag + 1, "done": True, "ok": False})
            for name, rssi, auth in [("Office", -30, 5), ("Home", -73, 3),
                                     ("Home", -42, 3), ("客厅", -60, 7)]:
                self.device._event({"evt": "wifi_scan", "id": tag,
                                    "name": base64.b64encode(name.encode()).decode(),
                                    "rssi": rssi, "auth": auth, "current": name == "客厅"})
            self.device._event({"evt": "wifi_scan", "id": tag, "done": True, "ok": True})
            return True
        self.device.usb.send_frame.side_effect = respond
        results = self.device.scan()
        self.assertEqual([n["ssid"] for n in results], ["客厅", "Home", "Office"])
        self.assertEqual(results[1]["rssi"], -42)
        self.assertFalse(results[2]["supported"])
        self.assertIsNone(self.device.scan_request)

    def test_wireless_scan_and_change_do_not_repair(self):
        with self.client(self.w.token) as ws, concurrent.futures.ThreadPoolExecutor(1) as pool:
            ws.send('{"evt":"rx_ok","via":"wifi","music":false}')
            self.until(lambda: self.w.rx_ok_count == 1)
            job = pool.submit(self.device.scan)
            scan = json.loads(ws.recv(timeout=1))
            self.assertEqual(scan["cmd"], "wifi_scan")
            with self.assertRaises(ValueError):
                self.device.scan()
            ws.send(json.dumps({"evt": "wifi_scan", "id": scan["id"], "done": True, "ok": True}))
            self.assertEqual(job.result(1), [])
            self.device.provision("test", "private-test", wireless=True)
            frame = json.loads(ws.recv(timeout=1))
            self.assertEqual(set(frame), {"cmd", "ssid", "password"})
            self.assertEqual(frame["cmd"], "wifi_change")
            self.device.usb.send_frame.assert_not_called()

    def test_ordered_ota(self):
        image = bytearray(65536)
        image[0], image[12] = 0xE9, 9
        with self.client(self.w.token) as ws, concurrent.futures.ThreadPoolExecutor(1) as pool:
            ws.send('{"evt":"rx_ok","via":"wifi","music":false}')
            self.until(lambda: self.w.rx_ok_count == 1)
            job = pool.submit(self.w.update, image)
            start = json.loads(ws.recv(timeout=1))
            self.assertEqual(start["size"], len(image))
            received = bytearray()
            ws.send('{"evt":"ota","next":0}')
            while len(received) < len(image):
                packet = json.loads(ws.recv(timeout=1))
                self.assertEqual(packet["offset"], len(received))
                received.extend(base64.b64decode(packet["data"]))
                ws.send(json.dumps({"evt": "ota", "next": len(received)}))
            job.result(2)
            self.assertEqual(received, image)
