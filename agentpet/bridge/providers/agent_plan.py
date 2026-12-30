"""Portable quota adapter. No workspace login, network access or embedded account."""
import threading
import time


class AgentPlanProvider:
    def __init__(self):
        self.lock = threading.Lock()
        self.usage_sample = self.last_burn_event = None
        self.last_snapshot = {"live": False, "stale": False, "burn_event": None}

    @staticmethod
    def pick_tier(raw_quota):
        if raw_quota >= 6500:
            return "black"
        if raw_quota >= 2500:
            return "gold"
        if raw_quota >= 1500:
            return "silver"
        return "blue"

    def _observe_usage(self, period, total, now):
        # This is a delta between two quota snapshots, not a per-request bill.
        previous = self.usage_sample
        cents = round(total * 100)
        self.usage_sample = (period, cents, now)
        self.last_burn_event = None
        if previous is None or previous[0] != period or not 0 <= now - previous[2] <= 45:
            return
        delta = cents - previous[1]
        if delta >= 100:
            self.last_burn_event = {"amount": delta / 100, "rounded": round(delta / 100),
                                    "ts": int(now * 1000)}

    def trigger_mock_burn(self, amount):
        with self.lock:
            self.last_burn_event = {
                "amount": round(float(amount), 2),
                "rounded": max(1, int(round(float(amount)))),
                "ts": int(time.time() * 1000),
            }
            self.last_snapshot["burn_event"] = self.last_burn_event
            return self.last_burn_event

    def get(self, force=False):
        # Replace this method with your own authorized data source.
        # Return live=True only for a genuine snapshot, with success_ts in seconds.
        with self.lock:
            return dict(self.last_snapshot)
