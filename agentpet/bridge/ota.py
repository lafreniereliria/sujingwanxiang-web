"""Explicit local OTA request. Only the current project's fixed S3 image is eligible."""
import hashlib
import http.client
import json
import os
from pathlib import Path

from wireless import HOME

IMAGE = Path(__file__).resolve().parents[1] / "firmware/.pio/build/waveshare_esp32s3_35b/firmware.bin"
REQUEST = HOME / "ota.request"


def install(link):
    # A browser alone cannot stage an update. Consume a one-use local file.
    digest = REQUEST.read_bytes()
    REQUEST.unlink()
    image = IMAGE.read_bytes()
    if hashlib.sha256(image).digest() != digest:
        raise ValueError("固件已变化，请重新确认")
    link.update(image)


if __name__ == "__main__":
    if not IMAGE.is_file():
        raise SystemExit("请先运行 pio run -d firmware 编译固件")
    if not HOME.is_dir():
        raise SystemExit("请先选板并启动本工程的 Bridge 完成配对")
    digest = hashlib.sha256(IMAGE.read_bytes()).digest()
    if input("请连接充电器并停止播放。确认无线升级并重启桌宠？输入 YES：") != "YES":
        raise SystemExit("未执行升级")
    conn = http.client.HTTPConnection("127.0.0.1", int(os.getenv("AGENTPET_PORT", "8765")), timeout=600)
    with REQUEST.open("xb") as f:
        f.write(digest)
    try:
        conn.request("POST", "/api/ota", headers={"X-AgentPet": "ota"})
        data = json.load(conn.getresponse())
        if not data.get("ok"):
            raise SystemExit(data.get("error", "升级失败"))
        print("设备已校验固件，正在重启。请确认 Wi-Fi 重新连接。")
    finally:
        REQUEST.unlink(missing_ok=True)
        conn.close()
