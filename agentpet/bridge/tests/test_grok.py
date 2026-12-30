"""No real IDE events or live tasks are created by these tests."""
import json
import os
import subprocess
import sys
import unittest
from pathlib import Path
from unittest.mock import patch

BRIDGE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(BRIDGE))
from daemon import to_serial_frame
from agentpet_hook import send
from grok_hook import event_payload
from providers.agent_hooks import AgentHookTracker


class TestGrok(unittest.TestCase):
    def setUp(self):
        self.tracker = AgentHookTracker(seed_demo=False)
        self.meta = {"conversation_id": "private-id", "workspace_roots": ["/private/ws/Demo"]}

    def emit(self, event, **kwargs):
        item = event_payload(event, {**self.meta, **kwargs})
        if item:
            self.tracker.upsert_event(item["id"], item["tool"], item["project"],
                                      item["state"], item["summary"])
        return self.tracker.snapshot()

    def test_privacy_and_serial_contract(self):
        item = event_payload("postToolUse", {**self.meta, "prompt": "private prompt",
                             "tool_name": "Shell", "tool_input": {"command": "private command"},
                             "tool_output": "private output", "user_email": "private email"})
        self.assertNotIn("private", json.dumps(item))
        self.assertEqual(item["project"], "Demo")
        with patch("agentpet_hook.http.client.HTTPConnection") as http:
            send(item)
            http.assert_called_once_with("127.0.0.1", 8765, timeout=0.18)
            self.assertEqual(http.return_value.request.call_args.args[:2], ("POST", "/api/hook"))
            send(event_payload("stop", {**self.meta, "status": "aborted"}))
            self.assertEqual(http.return_value.request.call_args.args[1], "/api/hook/end")
        snapshot = self.emit("postToolUse", tool_name="Shell")
        task = to_serial_frame({"agents": snapshot})["agents"]["items"][0]
        self.assertEqual((task["tool"], task["summary"]), ("Grok Build", "处理中: 终端"))

    def test_multiple_turns_sessions_and_abort(self):
        self.assertEqual(self.emit("beforeSubmitPrompt")["running"], 1)
        self.assertEqual(self.emit("postToolUse", subagent_id="child")["running"], 1)
        self.assertEqual(self.emit("postToolUse", conversation_id="parallel")["running"], 2)
        self.assertEqual(self.emit("stop", status="completed")["done_today"], 1)
        self.assertEqual(self.emit("stop", status="completed")["done_today"], 1)
        self.assertEqual(self.emit("sessionEnd")["running"], 1)
        self.assertEqual(self.emit("beforeSubmitPrompt")["running"], 2)
        self.assertEqual(self.emit("stop", status="aborted")["running"], 1)
        self.assertEqual(self.emit("sessionEnd", conversation_id="parallel")["items"], [])
        self.assertEqual(self.emit("stop", status="error")["errors"], 1)
        self.assertEqual(self.emit("beforeSubmitPrompt")["errors"], 0)
        self.assertEqual(self.emit("stop", status="completed")["done_today"], 2)

    def test_expiration_and_clock(self):
        with patch("providers.agent_hooks.time.time", return_value=1700000000):
            self.emit("beforeSubmitPrompt")
        with patch("providers.agent_hooks.time.time", return_value=1700001810):
            self.assertFalse(self.tracker.snapshot()["items"])
            self.emit("stop", status="completed")
        with patch("providers.agent_hooks.time.time", return_value=1700001840):
            self.assertEqual(self.tracker.snapshot()["items"][0]["elapsed_s"], 0)
        with patch("providers.agent_hooks.time.time", return_value=1700088240):
            self.assertEqual(self.tracker.snapshot()["done_today"], 0)

    def test_invalid_input_does_not_block_or_print_payload(self):
        for event, expected in [("beforeSubmitPrompt", {"continue": True}), ("stop", {})]:
            proc = subprocess.run([sys.executable, "-I", os.fspath(BRIDGE / "grok_hook.py"), event],
                                  input=b"invalid", capture_output=True, check=True, timeout=2)
            self.assertEqual(json.loads(proc.stdout), expected)
            self.assertFalse(proc.stderr)
