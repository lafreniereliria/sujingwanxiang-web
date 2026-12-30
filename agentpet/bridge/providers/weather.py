"""
Open-Meteo 实时天气 Provider（零 API Key，15 分钟缓存，断网平滑降级）
"""
import json
import os
import time
import urllib.request

WMO_MAP = {
    0: ("晴", "sun"),
    1: ("晴间多云", "sun"),
    2: ("多云", "cloud"),
    3: ("阴", "cloud"),
    45: ("雾", "fog"),
    48: ("冻雾", "fog"),
    51: ("毛毛雨", "rain"),
    53: ("小雨", "rain"),
    55: ("中雨", "rain"),
    61: ("小雨", "rain"),
    63: ("中雨", "rain"),
    65: ("大雨", "rain"),
    71: ("小雪", "snow"),
    73: ("中雪", "snow"),
    75: ("大雪", "snow"),
    80: ("阵雨", "rain"),
    95: ("雷阵雨", "storm"),
}


class WeatherProvider:
    def __init__(self):
        self.city = os.environ.get("AGENTPET_CITY", "").strip()
        try:
            self.lat = float(os.environ.get("AGENTPET_LAT", ""))
            self.lon = float(os.environ.get("AGENTPET_LON", ""))
            self.enabled = bool(self.city) and -90 <= self.lat <= 90 and -180 <= self.lon <= 180
        except ValueError:
            self.enabled = False
        self.cached_at = 0.0
        self.cache = {
            "city": self.city,
            "temp_c": 4,
            "min_c": -3,
            "max_c": 6,
            "humidity": 38,
            "desc": "晴",
            "icon": "sun",
            "live": False,
        }

    def get(self, force=False):
        if not self.enabled:
            return {"live": False}
        now = time.time()
        if not force and self.cache.get("live") and (now - self.cached_at) < 900:
            return dict(self.cache)
        try:
            url = (
                f"https://api.open-meteo.com/v1/forecast?"
                f"latitude={self.lat}&longitude={self.lon}"
                f"&current=temperature_2m,relative_humidity_2m,weather_code"
                f"&daily=temperature_2m_max,temperature_2m_min"
                f"&timezone=Asia%2FShanghai&forecast_days=1"
            )
            req = urllib.request.Request(url, headers={"User-Agent": "AgentPet-Bridge/1.0"})
            with urllib.request.urlopen(req, timeout=6) as resp:
                data = json.loads(resp.read().decode("utf-8"))
            cur = data.get("current") or {}
            daily = data.get("daily") or {}
            if cur.get("temperature_2m") is None:
                raise ValueError("no current weather")
            code = int(cur.get("weather_code", 0))
            desc, icon = WMO_MAP.get(code, ("多云", "cloud"))
            self.cache = {
                "city": self.city,
                "temp_c": round(float(cur.get("temperature_2m", 0)), 1),
                "min_c": round(float((daily.get("temperature_2m_min") or [0])[0]), 1),
                "max_c": round(float((daily.get("temperature_2m_max") or [0])[0]), 1),
                "humidity": int(cur.get("relative_humidity_2m", 40)),
                "desc": desc,
                "icon": icon,
                "live": True, "success_ts": int(time.time()),
            }
            self.cached_at = now
        except Exception:
            if self.cache.get("success_ts"):
                self.cache = dict(self.cache, live=False, stale=True)
        return dict(self.cache)
