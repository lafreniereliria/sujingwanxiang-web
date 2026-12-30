"""Only synthetic devices, mock providers and temporary settings in these tests."""
import contextlib
import copy
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT / "bridge")]
import configure
import hooks
import kit_settings
import serial_link
from wireless import DeviceLink
from grok_hook import event_payload
from providers.agent_plan import AgentPlanProvider
from providers.weather import WeatherProvider
from providers.codex_activity import CodexActivity


class ShareTests(unittest.TestCase):
    def test_no_unconfigured_serial_or_wss(self):
        with patch.object(serial_link.list_ports, "comports", side_effect=AssertionError):
            self.assertIsNone(serial_link.SerialLink()._find_port())
        link = DeviceLink(None)
        link.usb.device_id = None
        with patch.object(link.wifi, "start") as start:
            link.start()
            start.assert_not_called()

    def test_port_change_and_explicit_selection(self):
        port = Mock(vid=0x303A, pid=0x1001, device="PORTest", serial_number="demo-board")
        with tempfile.TemporaryDirectory() as root, patch.object(kit_settings, "HOME", Path(root)), \
                patch.object(kit_settings, "CONFIG", Path(root) / "config.json"), \
                patch.object(serial_link.list_ports, "comports", return_value=[port]), \
                patch.dict(os.environ, {}, clear=True), contextlib.redirect_stdout(io.StringIO()):
            configure.main(["--port", port.device, "--codex-activity", "on"])
            kit_settings.load_preferences()
            self.assertEqual(kit_settings.device_serial(), "demo-board")
            self.assertEqual(os.environ["AGENTPET_CODEX_ACTIVITY"], "1")
            port.device = "NEW_PORT"
            self.assertEqual(serial_link.SerialLink(device_id="demo-board")._find_port(), "NEW_PORT")
            self.assertIsNone(serial_link.SerialLink(device_id="other")._find_port())
            configure.main(["--offline","--codex-activity","off"])
            self.assertNotIn("AGENTPET_DEVICE", kit_settings.read_preferences())

    def test_sources_off(self):
        with patch.dict(os.environ, {}, clear=True), patch("urllib.request.urlopen", side_effect=AssertionError):
            self.assertFalse(WeatherProvider().get(True)["live"])
            self.assertFalse(AgentPlanProvider().get(True)["live"])
            c = CodexActivity(None)
            c.start()
            self.assertEqual(c.state["status"], "disabled")

    def test_merge_and_remove_safely(self):
        template = {"hooks":{"Stop":[{"hooks":[{"command":"unrelated"}]}]}, "other":1}
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(io.StringIO()):
            f = Path(d) / "hooks.json"
            f.write_text(json.dumps(template))
            hooks.update_codex(f, False)
            value = json.loads(f.read_bytes())
            self.assertEqual(len(value["hooks"]), 6)
            self.assertEqual(value["hooks"]["Stop"][0], template["hooks"]["Stop"][0])
            hooks.update_codex(f, False)
            self.assertEqual(len(list(Path(d).glob("*.bak"))), 1)
            hooks.update_codex(f, True)
            self.assertEqual(json.loads(f.read_bytes()), template)
            bad = copy.deepcopy(template)
            bad["hooks"]["Stop"].append({"command":"other/agentpet_hook.py codex"})
            f.write_text(json.dumps(bad))
            with self.assertRaises(ValueError):
                hooks.update_codex(f, False)
            self.assertEqual(json.loads(f.read_bytes()), bad)

    def test_fragments_and_client_names(self):
        self.assertEqual(len(hooks.fragment("codex")["hooks"]), 6)
        self.assertEqual(len(hooks.fragment("grok")["hooks"]), 4)
        self.assertTrue(hooks.fragment("antigravity")["AgentPet"]["enabled"])
        for client, name in (("grok", "Grok Build"), ("cursor", "Cursor")):
            d = event_payload("beforeSubmitPrompt", dict(session_id="example", prompt="not sent"), client)
            self.assertEqual(d["tool"], name)
            self.assertNotIn("not sent", json.dumps(d))
        if os.name != "nt":
            line = hooks.fragment("codex")["hooks"]["Stop"][0]["hooks"][0]["command"]
            p = subprocess.run(line, shell=True, input=b"{}", capture_output=True, timeout=5, check=True)
            self.assertEqual(json.loads(p.stdout), {})

