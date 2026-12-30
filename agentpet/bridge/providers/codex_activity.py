"""Read only the desktop activity index. No prompts, chat files, tools or model I/O."""
import os
import sqlite3
import subprocess
import sys
import threading
import time
from contextlib import closing
from pathlib import Path

from agentpet_hook import task

# The catalog also contains chat text. Project only the local working folder,
# the session id (hashed before leaving the reader) and activity timestamps.
ACTIVE = """
    SELECT a.thread_id, c.cwd, a.observed_at_ms, c.source_recency_at
      FROM active_chat_turns a JOIN local_thread_catalog c ON c.thread_id=a.thread_id
     WHERE c.host_id='local' AND c.originator='Codex Desktop'
       AND c.thread_source='user' AND a.observed_at_ms>=?
       AND a.launch_id=(SELECT launch_id FROM active_chat_turns
                         ORDER BY observed_at_ms DESC LIMIT 1)
"""


def _command(args):
    return subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          text=True, env={"LC_ALL":"C", "PATH":"/bin:/usr/bin:/usr/sbin"},
                          timeout=2, check=False).stdout


class DesktopProcess:
    """Reject entries left by a prior app launch. Probe holders only at startup/relaunch."""
    def __init__(self, path):
        self.path = path
        self.pid = self.started = None
        self.last_check = float("-inf")

    def __call__(self):
        if self.pid:
            try:
                os.kill(self.pid, 0)
                return self.started
            except ProcessLookupError:
                self.pid = self.started = None
                self.last_check = float("-inf")
        if time.monotonic() - self.last_check < 6:
            return None
        self.last_check = time.monotonic()
        for pid in _command(["/usr/sbin/lsof","-nP","-t",str(self.path)]).split()[:32]:
            if not pid.isdecimal():
                continue
            line = _command(["/bin/ps","-p",pid,"-o","lstart=","-o","comm="]).strip()
            if not line.endswith(("/ChatGPT.app/Contents/MacOS/ChatGPT",
                                  "/Codex.app/Contents/MacOS/Codex")):
                continue
            # ps emits local wall time. Avoid depending on the user's locale.
            _, month, day, clock, year, _ = line.split(None, 5)
            m = "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split().index(month)+1
            self.started = time.mktime((int(year), m, int(day), *map(int,clock.split(":")), 0, 0, -1))
            self.pid = int(pid)
            return self.started
        return None


class CodexActivity:
    def __init__(self, tracker, path=None, process=None):
        self.tracker = tracker
        self.path = path or Path.home()/".codex"/"sqlite"/"codex.db"
        self.process = process or DesktopProcess(self.path)
        self.state = {"status":"starting","active":0}
        self.failure_at = None

    def read(self, started):
        # mode=ro sees committed WAL changes. Don't use immutable, which can miss them.
        result = {}
        with closing(sqlite3.connect(self.path.as_uri()+"?mode=ro", uri=True, timeout=0.10)) as db:
            db.execute("PRAGMA query_only=ON")
            db.execute("PRAGMA trusted_schema=OFF")
            for session, cwd, observed, recency in db.execute(ACTIVE, (int(started*1000),)):
                payload = task("codex", "Codex", session, cwd, "running")
                if payload:
                    result[payload["id"]] = (payload["project"], observed/1000, recency or 0)
        return result

    def poll(self):
        try:
            if not self.path.is_file():
                raise FileNotFoundError()
            started = self.process()
            rows = self.read(started) if started is not None else {}
            self.tracker.sync_codex(rows)
            self.state = {"status":"online" if started is not None else "app_offline",
                          "active":len(rows)}
            self.failure_at = None
        except (OSError, sqlite3.Error, ValueError, TypeError, subprocess.SubprocessError) as exc:
            # A transient database lock must not look like a finished task.
            now = time.monotonic()
            if self.failure_at is None:
                self.failure_at = now
            if now - self.failure_at >= 12:
                self.tracker.sync_codex({}, unavailable=True)
            self.state = {"status":"unavailable", "active":None, "reason":type(exc).__name__}

    def run(self, stop=None):
        stop = stop or threading.Event()
        while not stop.is_set():
            self.poll()
            stop.wait(1 if self.state["status"]=="online" else 3)

    def start(self):
        if sys.platform=="darwin" and os.environ.get("AGENTPET_CODEX_ACTIVITY","0")=="1":
            threading.Thread(target=self.run, name="codex-activity", daemon=True).start()
        else:
            self.state = {"status":"disabled","active":0}

