"""Exercise desktop events without creating cards on the connected device."""
import json
import sys
import threading
import unittest
from http.client import HTTPConnection
from http.server import ThreadingHTTPServer
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import daemon
from agentpet_hook import antigravity, codex, send
from grok_hook import event_payload
from providers.agent_hooks import AgentHookTracker


class TestDesktopHooks(unittest.TestCase):
    def cx(self, event, **fields):
        return codex(dict(hook_event_name=event, session_id="private-id", cwd="/private/ws/Demo",
                          prompt="private prompt", **fields))

    def ag(self, event, **fields):
        return antigravity(dict(hookEventName=event, conversationId="private-id",
                                workspacePaths=["/private/ws/Demo"], lastUserInput="private", **fields))

    def test_codex_permission_and_stop(self):
        self.assertEqual(self.cx("UserPromptSubmit")["state"], "running")
        item = self.cx("PermissionRequest", tool_input={"command": "private"})
        self.assertEqual(item["state"], "waiting")
        self.assertNotIn("private", json.dumps(item))
        self.assertEqual(self.cx("PostToolUse", tool_name="Bash")["state"], "running")
        self.assertEqual(self.cx("Stop")["state"], "done")
        self.assertEqual(self.cx("Interrupt")["state"], "cancelled")
        self.assertEqual(self.cx("SessionEnd")["state"], "closed")
        self.assertIsNone(self.cx("SubagentStop"))
        self.assertIsNone(self.cx("Stop", agent_id="child"))

    def test_antigravity_turn_and_background(self):
        self.assertEqual(self.ag("PreInvocation")["state"], "running")
        self.assertIsNone(self.ag("PreInvocation", invocationNum=1))
        item = self.ag("PostToolUse", toolCall={"name": "run_command", "args": "private"},
                       error="private error")
        self.assertNotIn("private", json.dumps(item))
        self.assertEqual(item["summary"], "处理中: 终端")
        self.assertEqual(item["state"], "running")
        for reason, expected in [("NO_TOOL_CALL", "done"), ("MAX_INVOCATIONS", "error"),
                                 ("ERROR", "error"), ("USER_CANCELED", "cancelled")]:
            self.assertEqual(self.ag("Stop", terminationReason=reason, fullyIdle=True)["state"], expected)
        self.assertEqual(self.ag("Stop", terminationReason="NO_TOOL_CALL", fullyIdle=False)["state"],
                         "running")

    def test_three_sources_local_bridge(self):
        tracker = AgentHookTracker(seed_demo=False)
        with ThreadingHTTPServer(("127.0.0.1", 0), daemon.BridgeHandler) as server:
            def connect(host, port, timeout):
                self.assertEqual((host, port), ("127.0.0.1", 8765))
                return HTTPConnection(host, server.server_port, timeout=timeout)

            thread = threading.Thread(target=server.serve_forever, args=(0.02,), daemon=True)
            thread.start()
            try:
                with patch.object(daemon.core, "hooks", tracker), \
                        patch("agentpet_hook.http.client.HTTPConnection", connect):
                    send(event_payload("beforeSubmitPrompt", {"conversation_id": "private-id"}))
                    send(self.cx("UserPromptSubmit"))
                    send(self.ag("PreInvocation"))
                    send(self.cx("PermissionRequest"))
                    wire = daemon.to_serial_frame({"agents": tracker.snapshot()})["agents"]
                    self.assertEqual({x["tool"] for x in wire["items"]},
                                     {"Codex", "Antigravity", "Grok Build"})
                    self.assertEqual(wire["items"][0]["state"], "waiting")
                    send(self.cx("Interrupt"))
                    send(self.ag("Stop", terminationReason="NO_TOOL_CALL", fullyIdle=True))
                    send(self.ag("Stop", terminationReason="NO_TOOL_CALL", fullyIdle=True))
                    snap = tracker.snapshot()
                    self.assertEqual((snap["running"], snap["waiting"], snap["done_today"]), (1, 0, 1))
                    self.assertEqual(len(snap["items"]), 2)
            finally:
                server.shutdown()
                thread.join()
