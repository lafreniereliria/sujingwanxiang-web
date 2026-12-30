"""One paired tablet, one active transport. No HTTP or control APIs on the LAN."""
import base64
import hashlib
import ipaddress
import json
import logging
import os
import queue
import secrets
import ssl
import subprocess
import threading
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path

from serial_link import SerialLink

from kit_settings import HOME, device_serial

DEVICE = device_serial()


def identity(folder):
    """Pin a dedicated self-signed server certificate over the physical USB link."""
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization as pem
    from cryptography.hazmat.primitives.asymmetric import ec

    folder.mkdir(mode=0o700, parents=True, exist_ok=True)
    keyfile, certfile, tokenfile = (folder / name for name in ("host.key", "host.pem", "device.token"))
    if not keyfile.exists():
        key = ec.generate_private_key(ec.SECP256R1())
        name = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, "agentpet.local")])
        now = datetime.now(timezone.utc)
        cert = (x509.CertificateBuilder().subject_name(name).issuer_name(name)
                .public_key(key.public_key()).serial_number(x509.random_serial_number())
                .not_valid_before(now - timedelta(days=1)).not_valid_after(now + timedelta(days=3650))
                .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
                .add_extension(x509.SubjectAlternativeName([x509.DNSName("agentpet.local")]), critical=False)
                .sign(key, hashes.SHA256()))
        with open(os.open(keyfile, os.O_CREAT | os.O_EXCL | os.O_WRONLY | getattr(os, "O_BINARY", 0), 0o600), "wb") as f:
            f.write(key.private_bytes(pem.Encoding.PEM, pem.PrivateFormat.PKCS8, pem.NoEncryption()))
        certfile.write_bytes(cert.public_bytes(pem.Encoding.PEM))
    if not tokenfile.exists():
        with open(os.open(tokenfile, os.O_CREAT | os.O_EXCL | os.O_WRONLY | getattr(os, "O_BINARY", 0), 0o600), "w") as f:
            f.write(secrets.token_hex(32))
    token = tokenfile.read_text().strip()
    if len(token) != 64 or not all(c in "0123456789abcdef" for c in token):
        raise ValueError("invalid device identity")
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.minimum_version = ssl.TLSVersion.TLSv1_2
    tls.load_cert_chain(certfile, keyfile)
    return tls, certfile.read_text(), token


def mac_hint(*args):
    try:
        return subprocess.check_output(args, timeout=2, text=True, stderr=subprocess.DEVNULL).strip()
    except (OSError, subprocess.SubprocessError):
        return ""


class Wireless:
    def __init__(self, callback):
        self.callback = callback
        self.lock = threading.Lock()
        self.server = self.out = None
        self.since = self.last_ack_at = self.last_tx_ts = 0
        self.last_tx_bytes = self.rx_ok_count = self.errors = 0
        self.last_rx_ack = None
        self.ota_lock = threading.Lock()
        self.ota_ack = queue.Queue(maxsize=2)

    def start(self, home=HOME, host="0.0.0.0", port=8766):
        from websockets.sync.server import serve
        tls, self.cert, self.token = identity(home)

        def authorize(ws, request):
            values = request.headers.get_all("Authorization")
            if (request.path != "/pet" or len(values) != 1 or not values[0].isascii()
                    or not secrets.compare_digest(values[0], "Bearer " + self.token)):
                return ws.respond(403, "Unpaired device\n")

        self.server = serve(self._session, host, port, ssl=tls, process_request=authorize,
                            origins=[None], compression=None, max_size=1024, max_queue=8,
                            open_timeout=4, close_timeout=1, ping_interval=5, ping_timeout=5)
        threading.Thread(target=self.server.serve_forever, daemon=True, name="pet-wss").start()

    def _session(self, ws):
        from websockets.exceptions import ConnectionClosed
        out = queue.Queue(maxsize=8)
        with self.lock:
            self.last_rx_ack = None
            self.last_ack_at = 0
            self.since = time.monotonic()
            self.out = out

        def transmit():
            try:
                while self.active() and self.out is out:
                    try:
                        ws.send(out.get(timeout=0.25))
                    except queue.Empty:
                        continue
            except (ConnectionClosed, OSError):
                pass
            finally:
                ws.close()

        threading.Thread(target=transmit, daemon=True, name="pet-write").start()
        try:
            for line in ws:
                if self.out is not out:
                    break
                try:
                    evt = json.loads(line)
                except (TypeError, ValueError):
                    self.errors += 1
                    continue
                if not isinstance(evt, dict):
                    continue
                if evt.get("evt") == "rx_ok" and evt.get("via") == "wifi":
                    self.last_rx_ack = evt
                    self.last_ack_at = time.monotonic()
                    self.rx_ok_count += 1
                elif evt.get("evt") == "rx_err":
                    self.errors += 1
                elif evt.get("evt") == "ota" and self.ota_lock.locked():
                    if not self.ota_ack.full():
                        self.ota_ack.put_nowait(evt.get("next"))
                elif evt.get("evt") in ("ack", "music_ack", "music_done", "music_error", "wifi_scan"):
                    self.callback(evt)
        except (ConnectionClosed, OSError):
            pass
        finally:
            with self.lock:
                if self.out is out:
                    self.out = None

    def active(self):
        return self.out is not None and time.monotonic() - (self.last_ack_at or self.since) < 3.5

    def update(self, image):
        if not 65536 <= len(image) <= 0x640000 or image[0] != 0xE9 or image[12:14] != b"\x09\x00":
            raise ValueError("不是 ESP32-S3 固件")
        if not self.ota_lock.acquire(blocking=False):
            raise ValueError("已有升级任务")
        try:
            session = self.out
            if not self.active() or not self.last_rx_ack or self.last_rx_ack.get("music"):
                raise ValueError("请先连接 Wi-Fi、停止播放并保持外部供电")
            self.ota_ack = queue.Queue(maxsize=2)
            frame = {"cmd": "ota_start", "size": len(image), "sha256": hashlib.sha256(image).hexdigest()}
            offset = 0
            while self.active() and self.out is session and self.send_frame(frame):
                if self.ota_ack.get(timeout=5) != offset:
                    raise ValueError("设备拒绝升级或校验失败，请检查外部供电")
                if offset == len(image):
                    return
                data = image[offset:offset + 2304]
                frame = {"cmd": "ota_chunk", "offset": offset, "data": base64.b64encode(data).decode()}
                offset += len(data)
            raise ValueError("无线连接中断")
        except queue.Empty:
            raise ValueError("升级回执超时，请确认设备状态") from None
        finally:
            self.ota_lock.release()

    def send_frame(self, frame):
        text = json.dumps(frame, ensure_ascii=False, allow_nan=False, separators=(",", ":"))
        size = len(text.encode())
        if size > 4096:
            raise ValueError("wireless frame exceeds device budget")
        out = self.out
        if out is None:
            return False
        try:
            out.put_nowait(text)
        except queue.Full:
            self.errors += 1
            return False
        self.last_tx_bytes, self.last_tx_ts = size, time.time()
        return True

    def status(self):
        last = self.last_ack_at
        return {"transport": "wifi", "connected": self.active(), "port": "WSS",
                "rx_ok_count": self.rx_ok_count, "rx_error_count": self.errors,
                "last_rx_ack": self.last_rx_ack, "last_tx_ts": int(self.last_tx_ts),
                "last_tx_bytes": self.last_tx_bytes,
                "ack_age_ms": int((time.monotonic() - last) * 1000) if last else None}


class DeviceLink:
    def __init__(self, callback):
        self.callback = callback
        self.scan_lock = threading.Lock()
        self.mac_ip = ""
        self.scan_request = None
        self.usb = SerialLink(on_device_event=self._event, device_id=DEVICE)
        self.wifi = Wireless(self._event)

    def _event(self, evt):
        if evt.get("evt") != "wifi_scan":
            return self.callback(evt)
        pending = self.scan_request
        if pending and evt.get("id") == pending[0]:
            try:
                pending[1].put_nowait(evt)
            except queue.Full:
                pass

    def scan(self):
        """Only return nearby names to the requesting local page. Never log or cache them."""
        if not self.scan_lock.acquire(blocking=False):
            raise ValueError("桌宠正在扫描，请稍后再试")
        try:
            tag = secrets.randbelow(0x7ffffffe) + 1
            results = queue.Queue(maxsize=96)
            self.scan_request = (tag, results)
            if not self.send_frame({"cmd": "wifi_scan", "id": tag}):
                raise ValueError("桌宠未连接，请检查 USB 或无线连接")
            deadline = time.monotonic() + 9
            networks = {}
            while True:
                event = results.get(timeout=max(0, deadline - time.monotonic()))
                if event.get("done"):
                    if not event.get("ok"):
                        raise ValueError("桌宠暂时无法扫描，请稍后重试")
                    break
                try:
                    raw = base64.b64decode(event["name"], validate=True)
                    name = raw.decode("utf-8")
                    rssi, auth = int(event["rssi"]), int(event["auth"])
                except (ValueError, KeyError, TypeError):
                    continue
                if not 1 <= len(raw) <= 32 or not name.isprintable() or not -127 <= rssi < 0:
                    continue
                security = {0: "开放", 1: "WEP", 2: "WPA", 3: "WPA2", 4: "WPA/WPA2",
                            5: "企业认证", 6: "WPA3", 7: "WPA2/WPA3"}.get(auth, "其他")
                item = {"ssid": name, "rssi": rssi, "security": security,
                        "supported": auth in (3, 4, 6, 7), "current": event.get("current") is True}
                prev = networks.get(name)
                if not prev or (item["supported"], rssi) > (prev["supported"], prev["rssi"]):
                    networks[name] = item
            return sorted(networks.values(), key=lambda x: (not x["current"], not x["supported"], -x["rssi"]))
        except queue.Empty:
            raise ValueError("扫描超时，请检查连接后重试") from None
        finally:
            self.scan_request = None
            self.scan_lock.release()

    def start(self):
        if not self.usb.device_id:
            return  # No pairable hardware in preview mode.
        try:
            self.wifi.start()
            threading.Thread(target=self._refresh_address, daemon=True, name="pet-address").start()
        except Exception as exc:
            logging.warning("Wireless unavailable; USB only: %s", type(exc).__name__)

    def _refresh_address(self):
        while True:
            # Don't wait on system tools in the audio/heartbeat thread.
            self.mac_ip = mac_hint("/usr/sbin/ipconfig", "getifaddr", "en0")
            time.sleep(30)

    @property
    def link(self):
        return self.wifi if self.wifi.active() else self.usb

    @property
    def connected(self):
        return self.wifi.active() or self.usb.connected

    @property
    def last_rx_ack(self):
        return self.link.last_rx_ack

    def poll_incoming(self):
        self.usb.poll_incoming()

    def send_frame(self, frame):
        link = self.link
        if link is self.usb and self.mac_ip and "mood" in frame:
            candidate = {**frame, "mac_ip": self.mac_ip}
            if len(json.dumps(candidate, ensure_ascii=False, separators=(",", ":")).encode()) < 4096:
                frame = candidate
        return link.send_frame(frame)

    def status(self):
        result = self.link.status()
        result.setdefault("transport", "usb" if result["connected"] else "offline")
        result["wireless_ready"] = self.wifi.server is not None
        return result

    def provision(self, ssid, password, ip="", wireless=False):
        if not self.wifi.server:
            raise ValueError("无线服务未就绪，请检查 Bridge 依赖及端口 8766")
        if not all(isinstance(s, str) and "\0" not in s for s in (ssid, password, ip)):
            raise ValueError("请检查网络信息")
        if not (1 <= len(ssid.encode()) <= 32 and 8 <= len(password.encode()) <= 63):
            raise ValueError("网络名称需 1–32 字节，密码需 8–63 字节")
        if self.scan_lock.locked():
            raise ValueError("请等待扫描完成")
        if wireless:
            if not self.wifi.active() or not self.wifi.last_rx_ack or not self.wifi.send_frame(
                    {"cmd": "wifi_change", "ssid": ssid, "password": password}):
                raise ValueError("无线连接中断，请用 USB 重新配网")
            return
        if not self.usb.ensure_connected():
            raise ValueError("请用数据线连接已配对的主板")
        host = mac_hint("/usr/sbin/scutil", "--get", "LocalHostName")
        ip = ip.strip() or mac_hint("/usr/sbin/ipconfig", "getifaddr", "en0")
        try:
            if ip:
                ip = str(ipaddress.IPv4Address(ip))
        except ValueError:
            raise ValueError("备用地址应为 Mac 的局域网 IPv4 地址") from None
        if not host and not ip:
            raise ValueError("请指定 Mac 的局域网 IPv4 地址")
        if not self.usb.send_frame({"cmd": "wifi_setup", "host": host, "ip": ip,
                                    "cert": self.wifi.cert, "token": self.wifi.token,
                                    "ssid": ssid, "password": password}):
            raise ValueError("USB 写入失败，检查数据线后重试")
