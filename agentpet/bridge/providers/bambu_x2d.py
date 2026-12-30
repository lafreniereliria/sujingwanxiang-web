"""
拓竹 X2D 打印机状态 Provider（独立自研，不依赖 PrintLab 非商用源码）
- 支持通过环境变量 BAMBUDDY_URL / BAMBUDDY_PRINTER_ID 读取 Bambuddy 开源 API
- 未配置时提供可调试状态接口，支持本地联调与固件测试
"""
import json
import os
import re
import secrets
import threading
import time
import urllib.request


def ams_slots(raw):
    """First AMS only. Preserve empty positions; Bambu tray colors may include alpha."""
    units = raw.get("ams") or []
    if isinstance(units, dict):
        units = units.get("ams") or []
    if not isinstance(units, list) or not units or not isinstance(units[0], dict):
        return []
    trays = units[0].get("tray", units[0].get("trays", units))
    if not isinstance(trays, list):
        return []
    slots = [{"slot": f"A{i+1}", "color": ""} for i in range(4)]
    for pos, tray in enumerate(trays[:4]):
        if not isinstance(tray, dict):
            continue
        idx = str(tray.get("id", pos))
        color = str(tray.get("tray_color") or tray.get("color") or "").lstrip("#")
        if idx not in ("0", "1", "2", "3"):
            continue
        if tray.get("exists") is False:
            continue
        slot = slots[int(idx)]
        if re.fullmatch(r"[0-9A-Fa-f]{6}(?:[0-9A-Fa-f]{2})?", color):
            slot["color"] = "#" + color[:6]
        slot["name"] = tray.get("tray_type") or tray.get("name") or ""
        remain = str(tray.get("remain", tray.get("remain_pct", "")))
        if re.fullmatch(r"[0-9]{1,3}", remain) and int(remain) <= 100:
            slot["remain_pct"] = int(remain)
    return slots


class BambuX2DProvider:
    def __init__(self):
        self.lock = threading.Lock()
        self.last_online = None
        self.alert = {}
        self.bambuddy_url = os.environ.get("BAMBUDDY_URL", "").rstrip("/")
        self.printer_id = os.environ.get("BAMBUDDY_PRINTER_ID", "1")
        self.state = {
            "online": False,
            "state": "offline",
            "model": "Bambu X2D",
            "file": "-",
            "progress": 0,
            "layer": 0,
            "total_layers": 0,
            "eta_min": 0,
            "nozzle_c": 0,
            "bed_c": 0,
            "chamber_c": 0,
            "ams": [],
        }

    def set_mock_progress(self, pct):
        with self.lock:
            pct = max(0, min(100, int(pct)))
            self.state["online"] = True
            self.state["total_layers"] = 210
            self.state["progress"] = pct
            self.state["layer"] = round(self.state["total_layers"] * pct / 100)
            self.state["eta_min"] = max(0, round((100 - pct) * 0.75))
            self.state["state"] = "finished" if pct == 100 else ("idle" if pct == 0 else "printing")
            return dict(self.state)

    def acknowledge(self, event):
        with self.lock:
            if self.alert.get("event") == event:
                self.alert["read"] = True

    def ingest(self, raw):
        """Read-only Bambuddy status. A terminal snapshot at startup isn't a transition."""
        now = int(time.time())
        with self.lock:
            if not raw.get("connected", raw.get("online", True)):
                self.state.update(online=False, state="offline", ams=[], attention=False, reason="")
                return dict(self.state)
            key = str(raw.get("state") or "unknown").lower()
            state = {"running":"printing", "pause":"paused", "finish":"finished", "failed":"error",
                     "completed":"finished", "prepare":"preparing", "slicing":"preparing"}.get(key,key)
            if state not in ("idle","printing","paused","finished","error","preparing"):
                state = "unknown"
            stage = str(raw.get("stg_cur", ""))
            fault = any(str(e.get("severity")) in ("1","2") for e in raw.get("hms_errors") or [] if isinstance(e,dict))
            reason = ""
            if state == "paused":
                if stage == "6":
                    reason = "runout"
                elif fault or stage in ("17","20","21","23","26","27","28","32","33","34","35"):
                    reason = "fault"
                elif stage == "16":
                    reason = "user"
                elif stage in ("5","30"):
                    reason = "gcode"
                else:
                    reason = "check"
            alert = state == "error" or reason in ("runout","fault","check")
            temperatures = raw.get("temperatures") or {}
            def temp(name):
                value = temperatures.get(name,raw.get(name+"_temper"))
                return round(float(value)) if value is not None else None
            def integer(name, fallback=0):
                return int(float(raw.get(name) if raw.get(name) is not None else fallback))
            next_state = dict(self.state, online=True, state=state, reason=reason, attention=alert,
                              ams=ams_slots(raw), progress=max(0,min(100,integer("progress"))),
                              layer=integer("layer_num"),total_layers=integer("total_layers",raw.get("total_layer_num") or 0),
                              eta_min=integer("remaining_time",-1), file=raw.get("subtask_name") or raw.get("current_print") or "-",
                              nozzle_c=temp("nozzle"), bed_c=temp("bed"), chamber_c=temp("chamber"))
            if self.last_online != (state,reason):
                complete = (state=="finished" and self.last_online and
                            self.last_online[0] in ("printing","preparing","paused"))
                self.alert = ({"event":secrets.randbelow(0x7ffffffe)+1,"since":now,"read":False,
                               "kind":"error" if alert else "done","tool":"X2D","page":4}
                              if complete or alert else {})
                self.last_online = (state,reason)
            self.state = next_state
            return dict(self.state)

    def get(self):
        if self.bambuddy_url:
            try:
                url = f"{self.bambuddy_url}/api/v1/printers/{self.printer_id}/status"
                with urllib.request.urlopen(url, timeout=3) as resp:
                    return self.ingest(json.load(resp))
            except Exception:
                return self.ingest({"connected":False})
        with self.lock:
            return dict(self.state)

    def current_alert(self):
        with self.lock:
            if not self.state["online"] or not self.alert or self.alert.get("read"):
                return {}
            result = dict(self.alert)
            result["age"] = max(0,int(time.time())-result.pop("since"))
            if result["kind"] == "done" and result["age"] >= 5:
                return {}
            return result
