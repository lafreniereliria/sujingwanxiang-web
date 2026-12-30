#!/usr/bin/env python3
"""
AgentPet 3.6.2 Mac Bridge Daemon
聚合:
  1. 额度适配接口（分享包默认离线）
  2. Open-Meteo 自定义城市实时天气 (15 分钟缓存)
  3. Grok Build / Codex / Antigravity Hook 实时任务事件 (POST /api/hook)
  4. 拓竹 X2D 打印进度 & AMS 余量 (Bambuddy API 或本地调试态)
输出:
  - HTTP API (/api/state, /api/agent-plan) + 托管本地 1:1 交互模拟器
  - Wi-Fi WSS 推送 JSON，USB-C 备用与首次配对
"""
import hashlib
import json
import logging
import os
import sys
import threading
import time
from datetime import datetime, timedelta, timezone
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import unquote

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from kit_settings import load_preferences
if __name__ == "__main__":
    load_preferences()
from providers.agent_hooks import AgentHookTracker, resolve_mood_and_led
from providers.agent_plan import AgentPlanProvider
from providers.codex_activity import CodexActivity
from providers.bambu_x2d import BambuX2DProvider
from providers.weather import WeatherProvider
from music import MusicPlayer, MAX_BYTES
from wireless import DeviceLink
import ota

HOST = "127.0.0.1"
PORT = int(os.environ.get("AGENTPET_PORT", "8765"))
STATIC_DIR = os.environ.get(
    "AGENTPET_SIM_DIR",
    str(Path(__file__).resolve().parent.parent / "simulator"),
)
BJ_TZ = timezone(timedelta(hours=8))
WEEKDAYS = ["星期一", "星期二", "星期三", "星期四", "星期五", "星期六", "星期日"]
WEEKDAYS_EN = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]
MOOD_EN = {
    "idle": "IDLE",
    "coding": "CODING",
    "waiting": "WAITING",
    "done": "DONE!",
    "error": "ERROR",
    "printing": "PRINTING",
    "sleeping": "SLEEPING",
    "burn": "BURN!",
}
ICON_EN = {
    "sun": "Clear",
    "cloud": "Cloudy",
    "fog": "Fog",
    "rain": "Rain",
    "snow": "Snow",
    "storm": "Storm",
}


def _ascii_only(text, fallback=""):
    cleaned = "".join(ch for ch in str(text or "") if 0x20 <= ord(ch) <= 0x7E).strip()
    return cleaned or fallback


def _display_text(text, limit, fallback):
    # Keep the wire compatible with the fixed byte buffers on the S3.
    cleaned = "".join(c for c in str(text or "") if " " <= c <= "~" or "\u4e00" <= c <= "\u9fff")
    return cleaned.strip().encode()[:limit].decode(errors="ignore") or fallback


def freshness(value, ttl):
    result = dict(value)
    last = value.get("success_ts")
    result["age_s"] = max(0, int(time.time()) - last) if last else -1
    if last and (result["age_s"] > ttl or not value.get("live")):
        result.update(live=False, stale=True, burn_event=None)
    return result


def notification(agents, printer_alert):
    pending = [x for x in agents["items"] if x["state"] in ("error","waiting") and not x["read"]]
    def card(item):
        return dict(event=item["event"], tool=item["tool"], page=3, age=item["age"],
                    kind="check" if item["uncertain"] else item["state"])
    if pending and pending[0]["state"] == "error":
        return card(pending[0])
    if printer_alert.get("kind") == "error":
        return printer_alert
    if pending:
        return card(pending[0])
    if printer_alert:
        return printer_alert
    if agents.get("completion") and agents["recent_done"] and agents["completion"]["age"] < 5:
        return card(agents["completion"])
    return {}


def to_serial_frame(frame):
    """与固件字符数组长度对齐，避免过长的任务摘要撑爆 4 KiB 接收缓冲。"""
    now_bj = datetime.fromtimestamp(frame.get("ts", time.time()), BJ_TZ)
    w = frame.get("weather") or {}
    ap = frame.get("agent_plan") or {}
    burn = (ap.get("burn_event") or {}) if ap.get("live") else {}
    alert = frame.get("alert") or {}
    # 旧 provider 在首次联网前会返回演示值，不能把它们作为真机读数发出。
    if not w.get("live") and not (w.get("stale") and w.get("success_ts")):
        w = {}
    if not ap.get("live") and not (ap.get("stale") and ap.get("success_ts")):
        ap = {}
    city = w.get("city") or ""
    ag = frame.get("agents") or {}
    pr = frame.get("printer") or {}
    slots = (pr.get("ams") or [])[:4] if pr.get("online") else []
    led = frame.get("led") or {}

    ap_agents = [
        {"name": _display_text(x.get("name"), 27, "-"), "amount": round(float(x.get("amount") or 0), 2)}
        for x in (ap.get("agents") or [])[:3]
    ]
    ag_items = [
        {
            "id": hashlib.sha256(str(it.get("id","")).encode()).hexdigest()[:12],
            "uncertain": bool(it.get("uncertain")),
            "tool": _ascii_only(it.get("tool"), "Agent")[:15],
            "project": _display_text(it.get("project"), 27, "ws"),
            "state": _ascii_only(it.get("state"), "running")[:11],
            "summary": _display_text(it.get("summary"), 47, "Active"),
            "elapsed_s": int(it.get("elapsed_s") or 0),
        }
        for it in (ag.get("items") or [])[:3]
    ]

    return {
        "v": 1, "bridge":"3.6.2",
        "sound": frame.get("sound", "none"),
        "alert": {**alert, "tool": _ascii_only(alert.get("tool"))[:15]} if alert else {},
        "ts": int(frame.get("ts") or now_bj.timestamp()),
        "time_str": frame.get("time_str", now_bj.strftime("%H:%M")),
        "date_str": f"{now_bj.strftime('%Y-%m-%d')} {WEEKDAYS_EN[now_bj.weekday()]}",
        "weekday": now_bj.weekday(),
        "mood": frame.get("mood", "idle"),
        "mood_label": MOOD_EN.get(frame.get("mood", "idle"), "IDLE"),
        "led": {
            "mode": led.get("mode", "solid"),
            "color": led.get("color", "#FFF2D6"),
            "brightness": int(led.get("brightness", 80)),
        },
        "weather": {
            "live": bool(w.get("live")),
            "stale": bool(w.get("stale")), "age_s": w.get("age_s", -1),
            "city": _display_text(city, 23, "Local"),
            "temp_c": round(float(w.get("temp_c") or 0), 1),
            "desc": _display_text(w.get("desc"), 15, ICON_EN.get(w.get("icon"), "--")),
            "icon": _ascii_only(w.get("icon"))[:7],
            "min_c": w.get("min_c"),
            "max_c": w.get("max_c"),
            "humidity": w.get("humidity"),
        },
        "agent_plan": {
            "live": bool(ap.get("live")),
            "stale": bool(ap.get("stale")), "age_s": ap.get("age_s", -1),
            "tier": _ascii_only(ap.get("tier"), "black")[:9],
            "raw_quota": round(float(ap.get("raw_quota") or 6500), 0),
            "remaining_amount": round(float(ap.get("remaining_amount") or 0), 2),
            "today_amount": round(float(ap.get("today_amount") or 0), 2),
            "used_amount": round(float(ap.get("used_amount") or 0), 2),
            "quota_amount": round(float(ap.get("quota_amount") or 0), 2),
            "quota_rem_pct": round(float(ap.get("quota_rem_pct") or 0), 1),
            "period_rem_pct": round(float(ap.get("period_rem_pct") or 0), 1),
            "booster_remaining": round(float(ap.get("booster_remaining") or 0)),
            "projected_gap": round(float(ap.get("projected_gap") or 0)),
            "updated_at": _ascii_only(ap.get("updated_at"))[:8],
            "holder": _display_text(ap.get("holder"), 23, "Token Sponsor"),
            "remaining_days": int(ap.get("remaining_days") or 0),
            "health": _ascii_only(ap.get("health"), "ok")[:9],
            "agents": ap_agents,
            "burn_event": {"ts": int(burn.get("ts") or 0), "amount": round(float(burn.get("amount") or 0), 2)},
        },
        "agents": {
            "running": int(ag.get("running") or 0),
            "waiting": int(ag.get("waiting") or 0),
            "done_today": int(ag.get("done_today") or 0),
            "items": ag_items,
        },
        "printer": {
            "reason": pr.get("reason",""),
            "state": _ascii_only(pr.get("state"), "offline")[:15],
            "file": _display_text(pr.get("file"), 35, "-"),
            "ams": [slot.get("color", "")[:7] for slot in slots],
            "materials": [_display_text(slot.get("name"), 15, "") for slot in slots],
            "remain": [slot.get("remain_pct", -1) for slot in slots],
            "progress": int(pr.get("progress") or 0),
            "layer": int(pr.get("layer") or 0),
            "total_layers": int(pr.get("total_layers") or 0),
            "eta_min": int(pr.get("eta_min") or 0),
            "nozzle_c": pr.get("nozzle_c"),
            "bed_c": pr.get("bed_c"),
            "chamber_c": pr.get("chamber_c"),
        },
    }


class BridgeCore:
    def __init__(self):
        self.weather = WeatherProvider()
        self.agent_plan = AgentPlanProvider()
        self.wake = threading.Event()
        self.hooks = AgentHookTracker(seed_demo=False, wake=self.wake)
        self.codex = CodexActivity(self.hooks)
        self.demo_printer = BambuX2DProvider()
        self.demo_plan = AgentPlanProvider()
        self.printer = BambuX2DProvider()
        self.music = MusicPlayer()
        self.serial = DeviceLink(self._on_device_event)
        # 每个数据源只发布已完成的快照。串口线程不碰网络，也不等 provider 的锁。
        self._latest = {"weather": {}, "agent_plan": {}, "printer": {"state": "offline"}}

    def _on_device_event(self, evt):
        kind = evt.get("evt")
        if kind == "ack":
            event = evt.get("id")
            if isinstance(event,int) and event > 0:
                self.hooks.ack_alerts(event)
                self.printer.acknowledge(event)
                self.wake.set()
        elif kind in ("music_ack", "music_done", "music_error"):
            self.music.event(evt)

    def build_frame(self, force_refresh=False):
        if force_refresh:
            self._latest["weather"] = self.weather.get(force=True)
            self._latest["agent_plan"] = self.agent_plan.get(force=True)
            self._latest["printer"] = self.printer.get()
        now_bj = datetime.now(BJ_TZ)
        w = freshness(self._latest["weather"], 960)
        ap = freshness(self._latest["agent_plan"], 45)
        ag = self.hooks.snapshot()
        pe = self.printer.current_alert()
        pr = dict(self._latest["printer"], recent_done=pe.get("kind")=="done")
        alert = notification(ag, pe)
        mood, mood_label, led, sound = resolve_mood_and_led(ag, pr, ap, now_bj)
        if alert and alert["kind"] in ("waiting", "error", "check"):
            focus = {"errors":int(alert["kind"]=="error"),"waiting":1}
            mood,mood_label,led,_ = resolve_mood_and_led(focus, {}, {}, now_bj)
        if mood in ("error","waiting","done") and not alert:
            # Keep task cards truthful, release banners, light and sound once acknowledged.
            mood,mood_label,led,_ = resolve_mood_and_led({"running":ag["running"]},
                {"state":"printing" if pr.get("state")=="printing" else "idle"}, ap, now_bj)
        sound = ({"waiting":"attention","error":"error","done":"done"}.get(alert.get("kind"),"none")
                 if alert.get("age",99) < 5 else "none")

        return {
            "v": 1,
            "ts": int(now_bj.timestamp()),
            "time_str": now_bj.strftime("%H:%M"),
            "date_str": f"{now_bj.year}年{now_bj.month}月{now_bj.day}日 · {WEEKDAYS[now_bj.weekday()]}",
            "mood": mood,
            "mood_label": mood_label,
            "led": led,
            "sound": sound,
            "alert": alert,
            "weather": w,
            "agent_plan": ap,
            "agents": {
                "running": ag["running"],
                "waiting": ag["waiting"],
                "done_today": ag["done_today"],
                "items": ag["items"],
            },
            "printer": pr,
            "serial": self.serial.status(),
        }

    def _refresh_loop(self, key, fetch, period):
        while True:
            try:
                previous = self._latest[key]
                current = fetch()
                self._latest[key] = current
                if key == "printer" and (current.get("state"),current.get("reason")) != (previous.get("state"),previous.get("reason")):
                    self.wake.set()
            except Exception as exc:
                logging.warning("%s refresh failed: %s", key, type(exc).__name__)
            time.sleep(period)

    def _serial_loop(self, stop=None):
        stop = stop or threading.Event()
        deadline = time.monotonic()
        while not stop.is_set():
            interval = 0.05
            try:
                self.serial.poll_incoming()
                if self.wake.is_set() or time.monotonic() >= deadline:
                    self.wake.clear()
                    # Independent 1 Hz heartbeat, with coalesced event-driven updates.
                    if time.monotonic() >= deadline:
                        deadline = time.monotonic() + 1.0
                    self.serial.send_frame(to_serial_frame(self.build_frame()))
                interval = self.music.tick(self.serial)
            except Exception as exc:
                logging.warning("serial tick failed: %s", type(exc).__name__)
            self.wake.wait(min(interval, max(0.001, deadline - time.monotonic())))

    def start_serial_loop(self):
        self.serial.start()
        self.codex.start()
        for key, fetch, period in (
            ("weather", self.weather.get, 30),
            ("agent_plan", self.agent_plan.get, 8),
            ("printer", self.printer.get, 2),
        ):
            threading.Thread(target=self._refresh_loop, args=(key, fetch, period),
                             name=key, daemon=True).start()
        threading.Thread(target=self._serial_loop, name="device", daemon=True).start()


core = BridgeCore()


class BridgeHandler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=STATIC_DIR, **kwargs)

    def log_message(self, fmt, *args):
        pass

    def _send_json(self, obj, status=200):
        body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Cache-Control", "no-store")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _read_json(self):
        length = int(self.headers.get("Content-Length", "0"))
        if length <= 0:
            return {}
        return json.loads(self.rfile.read(length).decode("utf-8"))

    def do_GET(self):
        path = self.path.split("?", 1)[0]
        if path in ("/music", "/wifi", "/", "/index.html", "/workday.html"):
            if path in ("/music", "/wifi"):
                if self.client_address[0] != "127.0.0.1":
                    return self.send_error(403)
                page = Path(__file__).with_name(path[1:] + ".html")
            else:
                page = Path(STATIC_DIR) / ("workday.html" if path == "/workday.html" else "index.html")
            try:
                html = page.read_bytes()
            except OSError:
                return self.send_error(404)
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(html)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Frame-Options", "DENY")
            self.end_headers()
            return self.wfile.write(html)
        if self.path == "/api/music":
            if self.client_address[0] != "127.0.0.1":
                return self.send_error(403)
            serial = core.serial.status()
            ack = serial["last_rx_ack"] or {}
            age = serial["ack_age_ms"]
            return self._send_json({**core.music.status(), "online": serial["connected"] and
                                    age is not None and age < 3000 and "music" in ack,
                                    "transport": serial["transport"],
                                    "volume": ack.get("volume"), "muted": ack.get("muted", False)})
        if self.path == "/api/wifi":
            s = core.serial.status()
            ack = s["last_rx_ack"] or {}
            active = s["ack_age_ms"] is not None and s["ack_age_ms"] < 3000
            return self._send_json({"ready": s["wireless_ready"], "via": s["transport"] if active else "offline",
                                    "wifi": ack.get("wifi", "") if active else "",
                                    "route": ack.get("route", "") if active else "",
                                    "rssi": ack.get("rssi", 0), "battery": ack.get("battery", -1),
                                    "charging": ack.get("charging", False)})
        if self.path.startswith("/api/state"):
            force = "force=1" in self.path
            return self._send_json(core.build_frame(force_refresh=force))
        if self.path.startswith("/api/agent-plan"):
            force = "force=1" in self.path
            if force:
                core._latest["agent_plan"] = core.agent_plan.get(force=True)
            return self._send_json(freshness(core._latest["agent_plan"],45))
        if self.path.startswith("/api/health"):
            return self._send_json({"ok": True,"version":"3.6.2","serial":core.serial.status(),
                                    "codex":core.codex.state,
                                    "printer_configured":bool(core.printer.bambuddy_url)})
        return super().do_GET()

    def do_POST(self):
        if self.path == "/api/ota":
            if (self.client_address[0] != "127.0.0.1" or self.headers.get("Origin")
                    or self.headers.get("Host") != f"127.0.0.1:{PORT}" or self.headers.get("X-AgentPet") != "ota"):
                return self.send_error(403)
            try:
                ota.install(core.serial.wifi)
            except OSError:
                return self._send_json({"error": "请通过 bridge/ota.py 确认升级"}, 403)
            except ValueError as exc:
                return self._send_json({"error": str(exc)}, 409)
            return self._send_json({"ok": True})
        if self.path in ("/api/wifi", "/api/wifi/scan"):
            host = self.headers.get("Host")
            if (self.client_address[0] != "127.0.0.1" or host not in (f"127.0.0.1:{PORT}", f"localhost:{PORT}")
                    or self.headers.get("Origin") != "http://" + host or self.headers.get("X-AgentPet") != "wifi"
                    or self.headers.get_content_type() != "application/json"):
                return self.send_error(403)
            if core.serial.wifi.ota_lock.locked() or core.music.status()["state"] == "playing":
                return self._send_json({"error": "请先停止播放或等待升级完成，再扫描或配网"}, 409)
            try:
                if not 0 < int(self.headers.get("Content-Length", "0")) <= 1024:
                    return self.send_error(413)
                fields = self._read_json()
            except (ValueError, TypeError, KeyError, OSError):
                return self._send_json({"error": "无效的配网请求"}, 400)
            try:
                if self.path == "/api/wifi/scan":
                    return self._send_json({"networks": core.serial.scan()})
                core.serial.provision(fields["ssid"], fields["password"], fields.get("ip", ""),
                                      wireless=fields.get("wireless") is True)
            except (TypeError, KeyError, UnicodeError, OSError):
                return self._send_json({"error": "请检查网络信息和设备连接"}, 400)
            except ValueError as exc:
                return self._send_json({"error": str(exc)}, 400)
            return self._send_json({"ok": True})
        if self.path.startswith("/api/music/"):
            return self._music_action()
        try:
            body = self._read_json()
        except Exception as e:
            return self._send_json({"ok": False, "error": str(e)}, status=400)

        if self.path in ("/api/hook", "/api/hook/end"):
            if (self.client_address[0] != "127.0.0.1" or self.headers.get("Origin") or
                not isinstance(body,dict) or
                any(not isinstance(body.get(k,""),str) for k in ("id","state","tool","summary","project")) or
                body.get("state","running") not in {"running","waiting","error","done","cancelled","closed"}):
                return self._send_json({"ok":False},400)
            if self.path == "/api/hook/end" and (not body.get("id") or body.get("state") not in ("closed", "cancelled")):
                return self._send_json({"ok": False, "error": "Invalid end event"}, 400)
            task = core.hooks.upsert_event(
                task_id=body.get("id") or f"{body.get('tool', 'agent')}-{body.get('project', 'ws')}",
                tool=body.get("tool", "Cursor"),
                project=body.get("project", "workspace"),
                state=body.get("state", "running"),
                summary=body.get("summary", ""),
            )
            return self._send_json({"ok": True, "task": task})

        if self.path == "/api/sim/burn":
            evt = core.demo_plan.trigger_mock_burn(body.get("amount", 1.0))
            return self._send_json({"ok": True, "burn_event": evt})

        if self.path == "/api/sim/printer":
            st = core.demo_printer.set_mock_progress(body.get("progress", 68))
            return self._send_json({"ok": True, "printer": st})

        if self.path == "/api/sim/ack":
            # Simulator acknowledgements never dismiss real tasks.
            return self._send_json({"ok": True})

        return self._send_json({"ok": False, "error": "Not found"}, status=404)

    def _music_action(self):
        host = self.headers.get("Host")
        if (self.client_address[0] != "127.0.0.1" or host not in (f"127.0.0.1:{PORT}", f"localhost:{PORT}")
                or self.headers.get("Origin", "http://" + host) != "http://" + host
                or self.headers.get("X-AgentPet") != "music"):
            return self.send_error(403)
        action = self.path.removeprefix("/api/music/")
        if action == "play" and core.serial.wifi.ota_lock.locked():
            return self._send_json({"error": "无线升级中"}, 409)
        try:
            if action == "load":
                length = int(self.headers.get("Content-Length", "0"))
                if not 0 < length <= MAX_BYTES or length % 2:
                    return self._send_json({"error": "请选择 17 分钟以内的音乐"}, 413)
                data = self.rfile.read(length)
                if len(data) != length:
                    raise ValueError("音频传输不完整")
                core.music.load(data, unquote(self.headers.get("X-Track", "Music")))
            else:
                core.music.control(action)
        except ValueError as exc:
            return self._send_json({"error": str(exc)}, 400)
        return self._send_json(core.music.status())


if __name__ == "__main__":
    server = ThreadingHTTPServer((HOST, PORT), BridgeHandler)
    core.start_serial_loop()
    print("USB target configured" if core.serial.usb.device_id else "Preview mode: USB/WSS disabled. Use tools/configure.py to select your board.", flush=True)
    print(f"AgentPet 3.6.2 Bridge Daemon listening on http://{HOST}:{PORT}/index.html", flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
