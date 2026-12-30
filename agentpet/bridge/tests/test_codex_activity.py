"""Local, synthetic data only. Exercise the same read-only WAL and merge paths."""
import json
import os
from pathlib import Path
import sqlite3
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import daemon
from agentpet_hook import codex
from providers.codex_activity import CodexActivity, DesktopProcess


class DesktopActivity(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.path = Path(self.tmp.name)/"codex.db"
        self.db = sqlite3.connect(self.path)
        self.addCleanup(self.db.close)
        self.db.executescript("""
          PRAGMA journal_mode=WAL;
          CREATE TABLE active_chat_turns(thread_id TEXT,launch_id TEXT,observed_at_ms INTEGER);
          CREATE TABLE local_thread_catalog(thread_id TEXT, host_id TEXT, cwd TEXT,
              originator TEXT, thread_source TEXT, source_recency_at REAL, display_title TEXT);
        """)
        self.core = daemon.BridgeCore()
        self.hook = self.core.hooks
        self.now = int(time.time())
        self.index = CodexActivity(self.hook,self.path,lambda:self.now-60)
        self.index.poll()
        self.assertEqual(self.index.state,{"status":"online","active":0})

    def row(self, name="A", folder="Demo", age=10, host="local", origin="Codex Desktop",
            source="user", launch="one", recency=None):
        self.db.execute("INSERT INTO active_chat_turns VALUES(?,?,?)",
                        (name,launch,(self.now-age)*1000))
        self.db.execute("INSERT INTO local_thread_catalog VALUES(?,?,?,?,?,?,?)",
                        (name,host,"/private/not-for-wire/"+folder,origin,source,
                         self.now-age if recency is None else recency,"do not forward this"))
        self.db.commit()

    def event(self, name, event):
        msg=codex(dict(session_id=name,hook_event_name=event,cwd="/private/Demo",tool_name="Bash"))
        self.hook.upsert_event(msg['id'],msg['tool'],msg['project'],msg['state'],msg['summary'])

    def frame(self):
        return daemon.to_serial_frame(self.core.build_frame())

    def test_live_wal_privacy_and_recovery(self):
        self.row("secret-thread")
        self.row("B","Work")
        self.row("C",host="remote")
        self.row("child",source="subagent")
        self.row("previous",age=90)
        self.row("old",launch="prior",age=32)
        self.row("other",origin="Another App")
        self.index.poll()
        first=self.frame()
        self.assertEqual(first["mood"],"coding")
        self.assertEqual(first["agents"]["running"],2)
        self.assertEqual({i["project"] for i in first["agents"]["items"]},{"Demo","Work"})
        self.assertLess(len(json.dumps(first).encode()),4096)
        for private in ("not-for-wire","do not forward this","secret-thread"):
            self.assertNotIn(private,json.dumps(first))
        self.assertTrue(self.core.wake.is_set())
        self.core.wake.clear()
        self.index.poll()
        self.assertFalse(self.core.wake.is_set())
        recovered=daemon.BridgeCore()
        CodexActivity(recovered.hooks,self.path,lambda:self.now-60).poll()
        self.assertEqual(recovered.hooks.snapshot()["running"],2)

    def test_disappearance_debounce_and_no_fake_done(self):
        self.row()
        self.index.poll()
        self.db.execute("DELETE FROM active_chat_turns")
        self.db.commit()
        self.index.poll()
        self.assertEqual(self.frame()["agents"]["running"],1)
        self.index.poll()
        self.assertEqual(self.frame()["agents"]["running"],0)
        self.assertEqual(self.frame()["agents"]["done_today"],0)
        self.assertFalse(self.frame()["alert"])

    def test_native_approval_wins_and_never_acknowledged_by_poll(self):
        self.row()
        self.index.poll()
        self.event("A","PermissionRequest")
        first=self.frame()
        self.index.poll()
        self.assertEqual(self.frame()["alert"],first["alert"])
        self.assertEqual(self.frame()["agents"]["waiting"],1)
        self.assertEqual(self.frame()["agents"]["running"],0)
        self.hook.ack_alerts(first["alert"]["event"])
        self.index.poll()
        self.assertFalse(self.frame()["alert"])
        self.event("A","PostToolUse")
        self.index.poll()
        self.assertEqual(len(self.frame()["agents"]["items"]),1)
        self.assertIn("终端",self.frame()["agents"]["items"][0]["summary"])

    def test_no_resurrection_after_end_and_same_thread_new_turn(self):
        self.row()
        self.index.poll()
        self.event("A","Stop")
        self.event("A","SessionEnd")
        self.index.poll()
        self.assertEqual(self.frame()["agents"]["running"],0)
        self.assertEqual(self.frame()["agents"]["done_today"],1)
        self.db.execute("UPDATE active_chat_turns SET observed_at_ms=?",((self.now+2)*1000,))
        self.db.commit()
        self.index.poll()
        self.assertEqual(self.frame()["agents"]["running"],0)
        self.db.execute("UPDATE local_thread_catalog SET source_recency_at=?",(self.now+3,))
        self.db.commit()
        self.index.poll()
        self.assertEqual(self.frame()["agents"]["running"],1)
        self.event("A","Interrupt")
        self.db.execute("UPDATE local_thread_catalog SET source_recency_at=?",(self.now-1,))
        self.db.commit()
        self.index.poll()
        self.assertEqual(self.frame()["agents"]["running"],0)

    def test_lock_or_schema_loss_does_not_clear_hooks(self):
        self.row()
        self.index.poll()
        self.event("B","UserPromptSubmit")
        self.db.execute("DROP TABLE active_chat_turns")
        self.db.commit()
        self.index.poll()
        self.assertEqual(self.index.state["status"],"unavailable")
        self.assertEqual(self.frame()["agents"]["running"],2)
        self.index.failure_at -= 15
        self.index.poll()
        self.assertEqual(self.frame()["agents"]["running"],1)
        self.assertEqual(self.frame()["agents"]["done_today"],0)

    def test_long_running_task_and_app_close(self):
        self.row()
        self.index.poll()
        with patch("providers.agent_hooks.time.time",return_value=self.now+4000):
            self.index.poll()
            snap=self.hook.snapshot()
            self.assertEqual(snap["running"],1)
            self.assertGreater(snap["items"][0]["elapsed_s"],3900)
        self.index.process=lambda:None
        self.index.poll()
        self.index.poll()
        self.assertEqual(self.index.state['status'],'app_offline')
        self.assertEqual(self.frame()["agents"]["running"],0)

    def test_native_task_first_and_lost_stop(self):
        self.event("A","UserPromptSubmit")
        self.row()
        self.index.poll()
        self.assertEqual(len(self.frame()["agents"]["items"]),1)
        self.db.execute("DELETE FROM active_chat_turns")
        self.db.commit()
        self.index.poll()
        with patch("providers.agent_hooks.time.time",return_value=self.now+4):
            self.index.poll()
            self.assertFalse(self.hook.snapshot()["items"])

    def test_mac_process_identity_and_pid_cache(self):
        proc=DesktopProcess(self.path)
        with patch("providers.codex_activity._command",side_effect=["36\n",
              "Tue Dec 29 11:52:49 2026    /Applications/ChatGPT.app/Contents/MacOS/ChatGPT\n"]) as command:
            start=proc()
            self.assertEqual(start,time.mktime((2026,12,29,11,52,49,0,0,-1)))
            with patch("providers.codex_activity.os.kill") as check:
                self.assertEqual(proc(),start)
                check.assert_called_once_with(36,0)
            self.assertEqual(command.call_count,2)

    def test_missing_db_and_disabled_sync(self):
        path=self.path.with_name("missing.db")
        absent=CodexActivity(self.hook,path,lambda:0)
        absent.poll()
        self.assertFalse(path.exists())
        with patch.dict(os.environ,{"AGENTPET_CODEX_ACTIVITY":"0"}):
            absent.start()
        self.assertEqual(absent.state["status"],"disabled")

if __name__=="__main__":
    unittest.main()
