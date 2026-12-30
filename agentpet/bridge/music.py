"""有界内存的单曲播放器：HTTP 只提交操作，串口线程独占设备和发送时序。"""
import base64
import threading
import time

RATE = 32000
PACKET = 1024
MAX_BYTES = 64 * 1024 * 1024


class MusicPlayer:
    def __init__(self):
        self.lock = threading.Lock()
        self.pcm = b""
        self.name = ""
        self.state = "idle"
        self.error = ""
        self.stream = 0
        self.stop_id = 0
        self.position = self.origin = self.seq = self.sent = 0
        self.usb_stream = False
        self.slots = 14
        self.pending = False
        self.due = self.timeout = self.probe = 0
        self.underruns = 0

    def status(self):
        with self.lock:
            return {"state": self.state, "name": self.name, "duration": len(self.pcm) / (2 * RATE),
                    "position": self.position / RATE, "error": self.error, "underruns": self.underruns}

    def _end(self, state, error=""):
        if self.state == "playing":
            self.stop_id = self.stream
        self.state, self.error = state, error
        self.pending = False

    def load(self, data, name):
        if not 0 < len(data) <= MAX_BYTES or len(data) % 2:
            raise ValueError("音频长度无效，单曲上限约 17 分钟")
        with self.lock:
            self._end("ready")
            self.pcm, self.name = data, name[:160]
            self.position = self.underruns = 0

    def control(self, action):
        with self.lock:
            if action == "stop":
                self._end("idle")
                self.position = 0
                self.pcm, self.name = b"", ""
            elif action == "pause":
                if self.state == "playing":
                    self._end("paused")
            elif action == "play":
                if not self.pcm:
                    raise ValueError("请先选一首歌")
                if self.state == "playing":
                    return
                if self.position * 2 >= len(self.pcm):
                    self.position = 0
                self.stream = self.stream % 0x7FFFFFFF + 1
                self.origin = self.position
                self.seq = self.sent = self.due = self.underruns = 0
                self.state, self.error = "playing", ""
            else:
                raise ValueError("未知播放操作")

    def event(self, evt):
        with self.lock:
            if self.state != "playing" or evt.get("id") != self.stream:
                return
            if evt["evt"] == "music_ack":
                if not self.seq < evt["next"] <= self.sent:
                    return
                self.seq = evt["next"]
                self.pending = self.sent > self.seq
                self.timeout = time.monotonic() + 1.5
                self.underruns = evt.get("underruns", 0)
                queued = evt["queued"]
                # 额外扣除 I2S DMA 中的约 128 ms，暂停续播不跳过尚未播出的部分。
                offset = max(0, self.seq * PACKET - queued - 4096)
                self.position = min(self.origin + offset, len(self.pcm) // 2)
                # Reserve space for in-flight packets and heartbeats. Older boards
                # keep stop-and-wait. Don't assume support based on a version string.
                target = 25 if self.slots == 32 and self.usb_stream else 9
                self.due = time.monotonic() + max(0, queued - target * PACKET) / RATE
            elif evt["evt"] in ("music_done", "music_error"):
                self.underruns = evt.get("underruns", 0)
                if evt.get("result") == "tx_complete" and evt.get("pa_off"):
                    self.position = len(self.pcm) // 2
                    self.state = "ended"
                else:
                    self.state, self.error = "error", evt.get("result", "设备播放异常")
                self.pending = False

    def tick(self, serial):
        """每次最多发送一行。支持扩展队列的 USB 最多三包在途，无线及旧版维持逐包确认。"""
        with self.lock:
            if self.stop_id:
                frame = {"cmd": "pcm_stop", "id": self.stop_id}
                self.stop_id = 0
            elif self.state != "playing":
                return 0.05
            else:
                now = time.monotonic()
                if not serial.connected or "music" not in (serial.last_rx_ack or {}):
                    self._end("error", "桌宠未连接")
                    return 0.01
                usb = (serial.last_rx_ack or {}).get("via") == "usb"
                self.usb_stream = usb
                self.slots = (serial.last_rx_ack or {}).get("pcm_slots",14)
                limit = 3 if usb and self.slots==32 else 1
                start = (self.origin + self.sent * PACKET) * 2
                if self.sent - self.seq >= limit or start >= len(self.pcm):
                    if now > self.timeout:
                        self._end("error", "音频回执超时，请检查 Wi-Fi 或 USB")
                        return 0.002
                    # S3 USB-JTAG 的短回执偶尔等到下一次双向传输才到达。
                    # 只询问队列，不重复发送 PCM，也不伪造桌宠心跳。
                    if now < self.probe:
                        return 0.002
                    frame = {"cmd": "pcm_poll", "id": self.stream}
                    self.probe = now + (0.048 if limit==3 else 0.025)
                elif now < self.due:
                    return min(0.01, self.due - now)
                else:
                    end = start + PACKET * 2
                    block = self.pcm[start:end].ljust(PACKET * 2, b"\0")
                    frame = {"cmd": "pcm", "id": self.stream, "seq": self.sent,
                             "data": base64.b64encode(block).decode("ascii"), "last": end >= len(self.pcm)}
                    self.pending = True
                    self.sent += 1
                    self.probe = now + (0.035 if limit==3 else 0.020)
                    self.timeout = now + 1.5
        if not serial.send_frame(frame):
            with self.lock:
                if self.state == "playing" and self.stream == frame["id"]:
                    self._end("error", "桌宠连接中断")
        return 0.002
