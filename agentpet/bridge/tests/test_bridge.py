"""
AgentPet 3.5 Mac Bridge 核心状态机、协议与优先级自动化测试
"""
import json
import os
import sys
import threading
import time
import unittest
from datetime import datetime, timedelta, timezone
from unittest.mock import Mock

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..")))

from providers.agent_hooks import AgentHookTracker, resolve_mood_and_led
from providers.agent_plan import AgentPlanProvider
from providers.bambu_x2d import BambuX2DProvider, ams_slots
from daemon import BridgeCore, to_serial_frame
from serial_link import SerialLink

BJ_TZ = timezone(timedelta(hours=8))


class TestAgentPetBridge(unittest.TestCase):
    def test_card_tier_thresholds(self):
        self.assertEqual(AgentPlanProvider.pick_tier(500), "blue")
        self.assertEqual(AgentPlanProvider.pick_tier(1499.99), "blue")
        self.assertEqual(AgentPlanProvider.pick_tier(1500), "silver")
        self.assertEqual(AgentPlanProvider.pick_tier(2499), "silver")
        self.assertEqual(AgentPlanProvider.pick_tier(2500), "gold")
        self.assertEqual(AgentPlanProvider.pick_tier(6499), "gold")
        self.assertEqual(AgentPlanProvider.pick_tier(6500), "black")

    def test_hook_tracker_replaces_demo_and_counts_done(self):
        tracker = AgentHookTracker(seed_demo=True)
        self.assertEqual(tracker.snapshot()["done_today"], 9)

        tracker.upsert_event("real-1", "Cursor", "AgentPet", "running", "Building LVGL")
        snap = tracker.snapshot()
        self.assertEqual(len(snap["items"]), 1)
        self.assertEqual(snap["running"], 1)

        tracker.upsert_event("real-1", "Cursor", "AgentPet", "done", "Build green")
        snap2 = tracker.snapshot()
        self.assertEqual(snap2["done_today"], 10)
        self.assertTrue(snap2["recent_done"])

        tracker.ack_alerts()
        self.assertFalse(tracker.snapshot()["recent_done"])

    def test_mood_priority_arbitration(self):
        daytime = datetime(2026, 12, 26, 14, 0, tzinfo=BJ_TZ)
        nighttime = datetime(2026, 12, 26, 1, 0, tzinfo=BJ_TZ)
        idle_printer = {"state": "idle", "progress": 0}
        printing_printer = {"state": "printing", "progress": 68}
        no_ap = {"burn_event": None}

        # P0: Error overrides everything (even waiting & burn)
        burn_ap = {"burn_event": {"amount": 3.5, "ts": int(time.time() * 1000)}}
        mood, _, led, _ = resolve_mood_and_led(
            {"errors": 1, "waiting": 2, "running": 1, "items": []}, printing_printer, burn_ap, daytime
        )
        self.assertEqual(mood, "error")
        self.assertEqual(led["color"], "#FF5252")

        # Approval remains visible during usage changes
        mood, label, led, _ = resolve_mood_and_led(
            {"errors": 0, "waiting": 1, "running": 0, "items": []}, printing_printer, burn_ap, daytime
        )
        self.assertEqual(mood, "waiting")
        self.assertEqual(led["mode"], "pulse")
        self.assertEqual(resolve_mood_and_led({}, printing_printer, burn_ap, daytime)[0], "burn")

        # P1: Waiting overrides coding & printing
        mood, _, led, _ = resolve_mood_and_led(
            {"errors": 0, "waiting": 1, "running": 2, "items": [{"tool": "Cursor", "state": "waiting"}]},
            printing_printer, no_ap, daytime,
        )
        self.assertEqual(mood, "waiting")
        self.assertEqual(led["color"], "#FFAE33")

        # P3: Coding overrides printing
        mood, _, _, _ = resolve_mood_and_led(
            {"errors": 0, "waiting": 0, "running": 1, "items": [{"tool": "Codex", "state": "running"}]},
            printing_printer, no_ap, daytime,
        )
        self.assertEqual(mood, "coding")

        # P3.5: Printing overrides idle/sleep
        mood, _, _, _ = resolve_mood_and_led(
            {"errors": 0, "waiting": 0, "running": 0, "recent_done": False, "items": []},
            printing_printer, no_ap, nighttime,
        )
        self.assertEqual(mood, "printing")

        # P5: Nighttime sleeping when idle
        mood, _, led, _ = resolve_mood_and_led(
            {"errors": 0, "waiting": 0, "running": 0, "recent_done": False, "items": []},
            idle_printer, no_ap, nighttime,
        )
        self.assertEqual(mood, "sleeping")
        self.assertEqual(led["mode"], "off")

    def test_printer_progress_and_ndjson_size_budget(self):
        pr = BambuX2DProvider()
        st = pr.set_mock_progress(100)
        self.assertEqual(st["state"], "finished")
        self.assertEqual(st["eta_min"], 0)

        frame_bytes = len(json.dumps(st, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))
        self.assertLess(frame_bytes, 1024)

    def test_serial_ticks_continue_during_forced_refresh(self):
        bridge = BridgeCore()
        entered, release, stop = threading.Event(), threading.Event(), threading.Event()
        frames = []

        def slow_weather(force=False):
            entered.set()
            release.wait(4)
            return {"live": True, "temp_c": 8}

        def receive(frame):
            frames.append(frame)
            if len(frames) == 2:
                stop.set()

        bridge.weather.get = slow_weather
        bridge.agent_plan.get = Mock(return_value={})
        bridge.printer.get = Mock(return_value={})
        bridge.serial = Mock()
        bridge.serial.send_frame.side_effect = receive
        bridge._latest["weather"] = {"live": True, "temp_c": -5}
        refresh = threading.Thread(target=bridge.build_frame, args=(True,))
        usb = threading.Thread(target=bridge._serial_loop, args=(stop,))
        refresh.start()
        try:
            self.assertTrue(entered.wait(1))
            usb.start()
            self.assertTrue(stop.wait(2.5))
            self.assertEqual([f["weather"]["temp_c"] for f in frames], [-5, -5])
            self.assertFalse(frames[0]["agent_plan"]["live"])
        finally:
            release.set()
            stop.set()
            refresh.join()
            if usb.ident is not None:
                usb.join()
        self.assertEqual(bridge.build_frame()["weather"]["temp_c"], 8)

    def test_serial_budget_for_long_hooks_and_escaped_text(self):
        text = '中文"\\' * 2000
        task = dict.fromkeys(("tool", "project", "summary", "state"), text)
        frame = to_serial_frame({
            "ts": 0, "agents": {"items": [task] * 5},
            "weather": {"live": True, "city": text, "desc": text},
            "agent_plan": {"live": True, "agents": [{"name": text}] * 5, "burn_event": {"extra": text}},
            "printer": {"file": text},
        })
        self.assertEqual(frame["date_str"], "1970-01-01 Thu")
        self.assertEqual(len(frame["agents"]["items"]), 3)
        summary = frame["agents"]["items"][0]["summary"]
        self.assertTrue(summary.startswith("中文"))
        self.assertLessEqual(len(summary.encode()), 47)
        self.assertNotIn("\ufffd", summary)
        wire = json.dumps(frame, ensure_ascii=False, separators=(",", ":")) + "\n"
        self.assertLessEqual(len(wire.encode()), 4096)

    def test_home_weather_accessory_and_real_ams(self):
        printer = {"online": True, "state": "printing", "ams": ams_slots({
            "ams": [{"tray": [{"id": "2", "tray_color": "112233FF"},
                              {"id": "0", "color": "#008800"}, {"id": "3", "color": "oops"}]}]})}
        frame = to_serial_frame({"ts": 0, "printer": printer,
                                 "weather": {"live": True, "city": "示例城区", "desc": "晴"}})
        self.assertEqual(frame["weekday"], 3)
        self.assertEqual(frame["weather"]["desc"], "晴")
        self.assertEqual(frame["weather"]["city"], "示例城区")
        self.assertEqual(frame["printer"]["ams"], ["#008800", "", "#112233", ""])
        printer["online"] = False
        self.assertFalse(to_serial_frame({"printer": printer})["printer"]["ams"])
        self.assertFalse(BambuX2DProvider().state["ams"])

    def test_detail_page_fields_and_missing_slot_data(self):
        frame = to_serial_frame({
            "agent_plan": {"live": True, "period_rem_pct": 13.9, "booster_remaining": 36,
                           "projected_gap": 45, "updated_at": "08:04:12",
                           "agents": [{"name": "模型工具", "amount": 10}]},
            "weather": {"live": True, "icon": "snow", "humidity": 0, "min_c": -13, "max_c": 0},
            "agents": {"items": [{"elapsed_s": 78}]},
            "printer": {"online": True, "state": "printing", "ams": ams_slots({
                "ams": {"ams": [{"tray": [{"id": 3, "tray_type": "PLA", "remain": 0},
                                          {"id": 1, "name": "拿铁棕", "remain_pct": 67},
                                          {"id": 2, "remain": 255}]}]}})},
        })
        self.assertEqual(frame["agent_plan"]["agents"][0]["name"], "模型工具")
        self.assertEqual(frame["agent_plan"]["period_rem_pct"], 13.9)
        self.assertEqual(frame["agent_plan"]["updated_at"], "08:04:12")
        self.assertEqual(frame["weather"]["humidity"], 0)
        self.assertEqual(frame["weather"]["min_c"], -13)
        self.assertEqual(frame["agents"]["items"][0]["elapsed_s"], 78)
        self.assertEqual(frame["printer"]["materials"], ["", "拿铁棕", "", "PLA"])
        self.assertEqual(frame["printer"]["remain"], [-1, 67, -1, 0])
        self.assertIsNone(frame["printer"]["bed_c"])

    def test_offline_demo_values_do_not_reach_board(self):
        frame = to_serial_frame({
            "weather": {"live": False, "temp_c": 12},
            "agent_plan": {"live": False, "remaining_amount": 123},
        })
        self.assertFalse(frame["weather"]["live"])
        self.assertFalse(frame["agent_plan"]["live"])
        self.assertEqual(frame["weather"]["temp_c"], 0)
        self.assertEqual(frame["agent_plan"]["remaining_amount"], 0)

    def test_short_write_drops_connection_without_blocking_flush(self):
        link = SerialLink()
        link.ensure_connected = Mock(return_value=True)
        conn = link.conn = Mock()
        conn.write.return_value = 1
        link.connected = True
        self.assertFalse(link.send_frame({"time_str": "10:00"}))
        conn.flush.assert_not_called()
        conn.close.assert_called_once()
        self.assertFalse(link.connected)

    def test_partial_ack_and_recovery_after_bad_lines(self):
        link = SerialLink()
        link.conn = Mock(in_waiting=100)
        link.connected = True
        link.conn.read.side_effect = [
            b'Booting\n{"evt":"rx_',
            b'ok"}\n{bad}\n{"evt":"rx_err"}\n{"evt":"rx_ok","page":2}\n',
            OSError("unplugged"),
        ]
        link.poll_incoming()
        self.assertEqual(link.rx_ok_count, 0)
        link.poll_incoming()
        self.assertEqual(link.rx_ok_count, 2)
        self.assertEqual(link.rx_error_count, 2)
        self.assertEqual(link.last_rx_ack["page"], 2)
        self.assertIsNotNone(link.status()["ack_age_ms"])
        link.poll_incoming()
        self.assertFalse(link.connected)
        self.assertIsNone(link.conn)


if __name__ == "__main__":
    unittest.main()
