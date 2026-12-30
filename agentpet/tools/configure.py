"""Choose a specific USB board or optional data sources. Never writes to the device."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "bridge"))
import kit_settings as settings


def candidates():
    from serial.tools import list_ports
    return [p for p in list_ports.comports() if (p.vid, p.pid) == (0x303A, 0x1001)]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--list", action="store_true", help="List matching USB ports only, without writing")
    mode.add_argument("--port", help="Exact port from --list. Persists the board serial, not its port number")
    mode.add_argument("--offline", action="store_true", help="Forget USB target, disable USB and WSS")
    parser.add_argument("--codex-activity", choices=("on", "off"), help="macOS local activity fallback (default off)")
    location = parser.add_mutually_exclusive_group()
    location.add_argument("--weather", nargs=3, metavar=("CITY", "LAT", "LON"))
    location.add_argument("--no-weather", action="store_true")
    args = parser.parse_args(argv)
    if args.list:
        ports = candidates()
        for p in ports:
            print(p.device, "303A:1001", "有序列号" if p.serial_number else "无序列号")
        if not ports:
            print("没有匹配的 303A:1001 设备。检查 USB 数据线或确认板型。")
        return
    values = settings.read_preferences()
    old = values.copy()
    if args.port:
        ports = candidates()
        chosen = [p for p in ports if p.device == args.port]
        if len(chosen) != 1 or not chosen[0].serial_number:
            parser.error("找不到唯一的有序列号的目标板。重新执行 --list")
        serial = chosen[0].serial_number
        if sum(p.serial_number == serial for p in ports) != 1:
            parser.error("多个设备序列号相同，请断开其他设备。")
        values["AGENTPET_DEVICE"] = serial
    if args.offline:
        values.pop("AGENTPET_DEVICE", None)
    if args.codex_activity:
        values["AGENTPET_CODEX_ACTIVITY"] = "1" if args.codex_activity == "on" else "0"
    if args.weather:
        city, lat, lon = args.weather
        try:
            if not city.strip() or not -90 <= float(lat) <= 90 or not -180 <= float(lon) <= 180:
                raise ValueError
        except ValueError:
            parser.error("请检查城市名、纬度和经度")
        values.update(AGENTPET_CITY=city.strip(), AGENTPET_LAT=lat, AGENTPET_LON=lon)
    if args.no_weather:
        for key in ("AGENTPET_CITY", "AGENTPET_LAT", "AGENTPET_LON"):
            values.pop(key, None)
    if values != old:
        settings.save_preferences(values)
        print("设置已保存，请重启 Bridge。已有环境变量优先。")
    print("本地配置 · USB", "已选板" if values.get("AGENTPET_DEVICE") else "未选板",
          "· Codex 桌面补偿", "开" if values.get("AGENTPET_CODEX_ACTIVITY")=="1" else "关",
          "· 天气", "开" if values.get("AGENTPET_CITY") else "关")


if __name__ == "__main__":
    main()

