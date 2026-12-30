"""
AI Agent (Grok Build / Codex / Antigravity / Cursor) 任务状态聚合器 + P0~P5 情绪仲裁状态机
"""
import secrets
import threading
import time
from datetime import datetime, timedelta, timezone

BJ_TZ = timezone(timedelta(hours=8))

STATE_PRIORITY = {"error": 0, "waiting": 1, "running": 2, "done": 3}
DESKTOP_AGENTS = {"Grok Build", "Codex", "Antigravity", "Cursor"}


class AgentHookTracker:
    def __init__(self, seed_demo=True, wake=None):
        self.wake = wake
        self.lock = threading.RLock()
        self._desktop_seen = set()
        self._desktop_missing = set()
        self._desktop_ended = {}
        self.tasks = {}
        self.done_today = 9 if seed_demo else 0
        self.day = datetime.now(BJ_TZ).date()
        self.last_done_ts = 0.0
        self.last_sound = "none"
        self.last_sound_ts = 0.0
        if seed_demo:
            now = time.time()
            self.tasks["demo-cursor"] = {
                "id": "demo-cursor",
                "tool": "Cursor",
                "project": "agent-pet",
                "state": "waiting",
                "summary": "等待批准: npm run build",
                "started_at": now - 78,
                "updated_at": now,
            }
            self.tasks["demo-codex"] = {
                "id": "demo-codex",
                "tool": "Codex",
                "project": "bridge-daemon",
                "state": "running",
                "summary": "正在生成 serial_link.py",
                "started_at": now - 245,
                "updated_at": now,
            }

    def _roll_day(self, now):
        day = datetime.fromtimestamp(now, BJ_TZ).date()
        if day != self.day:
            self.day = day
            self.done_today = 0

    def upsert_event(self, task_id, tool, project, state, summary=""):
        """每个会话只显示一张卡片，多轮完成分别计数。"""
        with self.lock:
            now = time.time()
            self._roll_day(now)
            prev = self.tasks.get(task_id)
            if tool == "Codex":
                # A Stop or Interrupt can arrive while the app still lists the turn.
                if state in ("closed", "cancelled", "done", "error"):
                    self._desktop_ended[task_id] = now
                else:
                    self._desktop_ended.pop(task_id, None)
                if prev:
                    prev.pop("index_only", None)
            changed = not prev or prev["state"] != state
            if changed and self.wake:
                self.wake.set()
            if state in ("cancelled", "closed"):
                # sessionEnd often follows stop: keep a completed card until it expires.
                if prev and (state == "cancelled" or prev["state"] in ("running", "waiting")):
                    self.tasks.pop(task_id)
                return None
            new_turn = prev and prev["state"] in ("done", "error") and state in ("running", "waiting")
            started_at = prev["started_at"] if prev and not new_turn else now
            if tool in DESKTOP_AGENTS and new_turn:
                self.last_done_ts = 0
            if not changed:
                prev.update(updated_at=now, summary=summary or state, project=project or "workspace")
                return dict(prev)
            if state == "done":
                if not prev or prev["state"] != "done":
                    self.done_today += 1
                self.last_done_ts = now
                self.last_sound = "done"
                self.last_sound_ts = now
            elif state == "waiting":
                self.last_sound = "attention"
                self.last_sound_ts = now
            elif state == "error":
                self.last_sound = "error"
                self.last_sound_ts = now

            self.tasks[task_id] = {
                "id": task_id,
                "tool": tool or "Agent",
                "event": secrets.randbelow(0x7ffffffe) + 1,
                "read": False,
                "project": project or "workspace",
                "state": state,
                "summary": summary or state,
                "started_at": started_at,
                "updated_at": now,
            }
            # 如果用户传入真实事件，自动清理占位 demo 任务
            if not task_id.startswith("demo-"):
                self.tasks.pop("demo-cursor", None)
                self.tasks.pop("demo-codex", None)
            return dict(self.tasks[task_id])

    def sync_codex(self, active, unavailable=False):
        """Merge already-hashed local presence with richer hook states, under one lock."""
        with self.lock:
            now = time.time()
            current = set(active)
            entering = current - self._desktop_seen
            missing = self._desktop_seen - current
            # Require two consecutive observations. A disappearing row alone is
            # not evidence of success, an error, an approval or a completed task.
            gone = missing if unavailable else missing & self._desktop_missing
            for key in tuple(gone):
                old = self.tasks.get(key)
                if not old or old["state"] != "running":
                    continue
                if not old.get("index_only"):
                    if unavailable:
                        continue
                    if now-old["updated_at"] < 2:
                        gone.discard(key)  # A fresh hook can arrive before the index changes.
                        continue
                del self.tasks[key]
                if self.wake:
                    self.wake.set()
            self._desktop_missing = missing - gone
            self._desktop_seen = current | self._desktop_missing

            for key, (project, observed, recency) in active.items():
                old = self.tasks.get(key)
                if old and old["state"] in ("running", "waiting"):
                    if old.get("index_only"):
                        old["project"] = project
                    # Preserve the original start time and the age/priority of
                    # native events. Visibility does not acknowledge an alert.
                    continue
                # observed can also change when an unrelated turn starts. Use it
                # to detect a fresh session only after confirmed absence.
                signal_at = max(recency, observed) if key in entering else recency
                ended = self._desktop_ended.get(key)
                if ended is not None and signal_at <= ended:
                    continue
                if old and old["state"] in ("done","error") and signal_at <= old["updated_at"]:
                    continue
                self.upsert_event(key, "Codex", project, "running", "正在处理")
                t = self.tasks[key]
                t["index_only"] = True
                t["started_at"] = min(now, max(observed, recency))
            self._desktop_ended = {k:v for k,v in self._desktop_ended.items()
                                   if k in self._desktop_seen or now-v < 4}

    def clear_task(self, task_id):
        with self.lock:
            return self.tasks.pop(task_id, None) is not None

    def ack_alerts(self, event=None):
        """硬件短按确认已读：消除 done 庆祝态和重复声音"""
        with self.lock:
            for task in self.tasks.values():
                if event is None or task.get("event") == event:
                    task["read"] = True
                    if task["state"] == "done":
                        self.last_done_ts = 0.0
            if event is None:
                self.last_done_ts = 0.0
                self.last_sound = "none"
            if self.wake:
                self.wake.set()

    def snapshot(self):
        with self.lock:
            now = time.time()
            self._roll_day(now)
            # A killed IDE may never deliver stop/sessionEnd. Don't keep ghost cards forever.
            expired = [
                k for k, v in self.tasks.items()
                if (v["state"] == "done" and now - v["updated_at"] > 180)
                or (v["tool"] in DESKTOP_AGENTS and v["state"] != "waiting" and
                    not (v["state"]=="running" and k in self._desktop_seen) and
                    now - v["updated_at"] > (180 if v["state"] == "error" else 1800))
            ]
            for k in expired:
                self.tasks.pop(k, None)

            items = []
            running = 0
            waiting = 0
            errors = 0
            for v in self.tasks.values():
                if v["state"] == "running":
                    running += 1
                elif v["state"] == "waiting":
                    waiting += 1
                elif v["state"] == "error":
                    errors += 1
                items.append({
                    "id": v["id"],
                    "event": v.get("event", 0),
                    "read": v.get("read", False),
                    "age": max(0, int(now - v["updated_at"])),
                    "uncertain": v["state"] == "waiting" and now - v["updated_at"] > 1800,
                    "tool": v["tool"],
                    "project": v["project"],
                    "state": v["state"],
                    "summary": v["summary"],
                    "elapsed_s": max(0, int((v["updated_at"] if v["state"] in ("done", "error") else now)
                                            - v["started_at"])),
                })

            items.sort(key=lambda x: (x["state"] not in ("waiting","error"), x["read"] or x["uncertain"],
                                      STATE_PRIORITY.get(x["state"], 9), x["age"], -x["elapsed_s"]))
            recent_done = (now - self.last_done_ts) < 5 and not running
            sound = self.last_sound if (now - self.last_sound_ts) < 5 else "none"
            return {
                "running": running,
                "waiting": waiting,
                "errors": errors,
                "done_today": self.done_today,
                "recent_done": recent_done,
                "sound": sound,
                "items": items[:6],
                "completion": next((t for t in items if t["state"]=="done" and not t["read"]), None),
            }


def resolve_mood_and_led(agents_snap, printer_snap, agent_plan_snap, now_dt=None):
    """
    严格按 P0~P5 优先级仲裁最终桌宠情绪、标签、顶部 RGB 灯效与提示音
    """
    now_dt = now_dt or datetime.now(BJ_TZ)
    now_ms = int(time.time() * 1000)

    # P0: 报错 / 打印异常
    if agents_snap.get("errors", 0) > 0 or printer_snap.get("state") == "error" or printer_snap.get("attention"):
        return (
            "error",
            "发现异常/报错",
            {"mode": "pulse", "color": "#FF5252", "brightness": 220},
            "error",
        )

    # P1: Cursor / Codex 等你审批（最高日常痛点优先级）
    if agents_snap.get("waiting", 0) > 0:
        top = next((x for x in agents_snap.get("items", []) if x["state"] == "waiting"), None)
        label = f"{top['tool']} 等你审批" if top else "Agent 等你审批"
        return (
            "waiting",
            label,
            {"mode": "pulse", "color": "#FFAE33", "brightness": 200},
            "attention",
        )

    # P1.5: 相邻额度快照新增至少 $1。
    burn = (agent_plan_snap or {}).get("burn_event")
    if burn and burn.get("amount", 0) >= 1 and 0 <= now_ms - int(burn.get("ts", 0)) < 3500:
        return (
            "burn",
            f"烧掉 -${burn.get('amount', 1):.2f}!",
            {"mode": "flame", "color": "#FF6B2B", "brightness": 255},
            "burn",
        )

    # P2: 刚完成任务或打印完成
    if agents_snap.get("recent_done") or printer_snap.get("recent_done"):
        return (
            "done",
            "任务已完成!",
            {"mode": "solid", "color": "#38D39F", "brightness": 180},
            "done",
        )

    # P3: Agent 正在编码
    if agents_snap.get("running", 0) > 0:
        top = next((x for x in agents_snap.get("items", []) if x["state"] == "running"), None)
        label = f"{top['tool']} 编码中" if top else "Agent 编码中"
        return (
            "coding",
            label,
            {"mode": "breathe", "color": "#58B9FF", "brightness": 120},
            "none",
        )

    # P3.5: 拓竹 X2D 打印中
    if printer_snap.get("state") == "printing":
        return (
            "printing",
            f"X2D 打印 {printer_snap.get('progress', 0)}%",
            {"mode": "breathe", "color": "#38D39F", "brightness": 110},
            "none",
        )

    # P5: 深夜自动低亮休眠 (23:30 ~ 07:30)
    hhmm = now_dt.hour * 100 + now_dt.minute
    if hhmm >= 2330 or hhmm < 730:
        return (
            "sleeping",
            "Zzz 夜间休眠",
            {"mode": "off", "color": "#000000", "brightness": 0},
            "none",
        )

    # P4: 白天待机
    return (
        "idle",
        "待机摸鱼中",
        {"mode": "solid", "color": "#FFF2D6", "brightness": 60},
        "none",
    )
