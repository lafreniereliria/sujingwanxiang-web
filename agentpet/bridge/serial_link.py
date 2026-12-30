"""
USB-C 虚拟串口 (CDC) 自动发现与 NDJSON 双向帧通道
- 只匹配用户选定的 ESP32-S3 原生 USB CDC 序列号
- 未安装 pyserial 或未插硬件时平滑静默等待，零报错
"""
import json
import threading
import time

try:
    import serial  # type: ignore
    from serial.tools import list_ports
except ImportError:
    serial = None


class SerialLink:
    def __init__(self, baudrate=115200, on_device_event=None, device_id=None):
        self.baudrate = baudrate
        self.device_id = device_id
        self.on_device_event = on_device_event
        self.port_name = None
        self.conn = None
        self.lock = threading.Lock()
        self.connected = False
        self.last_tx_ts = 0.0
        self.last_tx_bytes = 0
        self.rx_ok_count = 0
        self.last_rx_ack = None
        self.last_ack_at = None
        self.rx_error_count = 0
        self._partial = bytearray()

    def status(self):
        last_ack = self.last_ack_at
        return {
            "pyserial_ready": serial is not None,
            "connected": self.connected,
            "port": self.port_name,
            "last_tx_ts": int(self.last_tx_ts),
            "last_tx_bytes": self.last_tx_bytes,
            "rx_ok_count": self.rx_ok_count,
            "last_rx_ack": self.last_rx_ack,
            "ack_age_ms": None if last_ack is None else int((time.monotonic() - last_ack) * 1000),
            "rx_error_count": self.rx_error_count,
        }

    def _find_port(self):
        if self.device_id:
            return next((p.device for p in list_ports.comports()
                         if (p.vid, p.pid) == (0x303A, 0x1001)
                         and p.serial_number == self.device_id), None)
        return None  # Never guess a serial device.

    def ensure_connected(self):
        if serial is None:
            return False
        with self.lock:
            if self.conn and self.conn.is_open:
                return True
            port = self._find_port()
            if not port:
                self.connected = False
                self.port_name = None
                return False
            try:
                conn = serial.Serial()
                conn.port = port
                conn.baudrate = self.baudrate
                conn.timeout = 0.05
                conn.write_timeout = 0.5
                conn.rts = False
                conn.dtr = True
                conn.open()
                self.conn = conn
                self.port_name = port
                self._partial.clear()
                self.last_ack_at = None
                self.last_rx_ack = None
                self.connected = True
                return True
            except Exception:
                self.connected = False
                self.conn = None
                return False

    def _disconnect(self):
        conn, self.conn = self.conn, None
        self.connected = False
        try:
            conn.close()
        except OSError:
            pass

    def send_frame(self, payload_dict):
        """发送单行紧凑 NDJSON 帧至 ESP32-S3"""
        if not self.ensure_connected():
            return False
        line = (json.dumps(payload_dict, ensure_ascii=False, allow_nan=False, separators=(",", ":")) + "\n").encode("utf-8")
        if len(line) > 4096:
            raise ValueError("serial frame exceeds device RX budget")
        with self.lock:
            try:
                # write_timeout 限制写入等待；不用可能无限阻塞的 tcdrain。
                if self.conn.write(line) != len(line):
                    raise OSError("incomplete serial write")
                self.last_tx_ts = time.time()
                self.last_tx_bytes = len(line)
                return True
            except OSError:
                self._disconnect()
                return False

    def poll_incoming(self):
        """读取硬件侧键/触摸回传事件（如 {"evt":"ack"}）"""
        if not self.connected or not self.conn:
            return
        with self.lock:
            try:
                size = min(self.conn.in_waiting, 4096)
                if not size:
                    return
                self._partial.extend(self.conn.read(size))
            except OSError:
                self._disconnect()
                return
            *lines, self._partial = self._partial.split(b"\n")
            if len(self._partial) > 4096:
                self._partial.clear()
                self.rx_error_count += 1
        for raw in lines:
            if not raw.startswith(b"{"):
                continue
            try:
                evt = json.loads(raw)
            except ValueError:
                self.rx_error_count += 1
                continue
            if evt.get("evt") == "rx_ok":
                self.rx_ok_count += 1
                self.last_rx_ack = evt
                self.last_ack_at = time.monotonic()
            elif evt.get("evt") == "rx_err":
                self.rx_error_count += 1
            elif self.on_device_event:
                self.on_device_event(evt)
