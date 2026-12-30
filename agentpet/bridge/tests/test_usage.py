import sys
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from daemon import to_serial_frame
from providers.agent_plan import AgentPlanProvider
from providers.agent_hooks import resolve_mood_and_led


class TestUsage(unittest.TestCase):
    def test_fresh_delta_uses_cents(self):
        provider = AgentPlanProvider()
        now = time.time()
        provider._observe_usage("monthly", 7.01, now - 10)
        self.assertIsNone(provider.last_burn_event)
        provider._observe_usage("monthly", 8.01, now)
        self.assertEqual(provider.last_burn_event["amount"], 1.0)
        plan = {"live": True, "burn_event": provider.last_burn_event}
        self.assertEqual(resolve_mood_and_led({}, {}, plan)[0], "burn")
        provider._observe_usage("monthly", 13.07, now)
        frame = to_serial_frame({"agent_plan": {"live": True, "burn_event": provider.last_burn_event}})
        self.assertEqual(frame["agent_plan"]["burn_event"]["amount"], 5.06)

    def test_no_replay_or_rollover_notification(self):
        provider = AgentPlanProvider()
        for period, amount, stamp in [("a", 5, 100), ("a", 5.99, 108), ("b", 90, 116),
                                      ("b", 110, 200), ("b", 110, 208)]:
            provider._observe_usage(period, amount, stamp)
            self.assertIsNone(provider.last_burn_event)
        for amount, seconds in [(1.1, -20), (4.7, 30), (0.99, 0)]:
            plan = {"burn_event": {"ts": int((time.time() + seconds) * 1000), "amount": amount}}
            self.assertNotEqual(resolve_mood_and_led({}, {}, plan)[0], "burn")
