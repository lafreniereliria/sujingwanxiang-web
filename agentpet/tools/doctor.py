"""Read local health indicators without displaying project names, serials or credentials."""
import http.client
import json
import os
import sys


def main():
    port = int(os.getenv("AGENTPET_PORT", "8765"))

    def get(path):
        c = http.client.HTTPConnection("127.0.0.1", port, timeout=3)
        try:
            c.request("GET", path)
            response = c.getresponse()
            if response.status != 200:
                raise ValueError(f"{path} HTTP {response.status}")
            return json.load(response)
        finally:
            c.close()

    d = get("/api/health")
    s = d["serial"]
    ack = s.get("last_rx_ack") or {}
    age = s.get("ack_age_ms")
    online = bool(s.get("connected")) and isinstance(age, int) and age < 3500
    w = get("/api/wifi")
    print("Bridge", d["version"], "· HTTP", port, "· Codex desktop", d.get("codex", {}).get("status", "-"))
    if online:
        print("Device", ack.get("fw", "-"), "·", s["transport"], "· ack", age, "ms · page", ack.get("page", "-"))
    else:
        print("No fresh device heartbeat. Expected in preview mode.")
    print("WSS ready", bool(w.get("ready")), "· via", w.get("via"), "· Wi-Fi", w.get("wifi") or "-",
          "· route", w.get("route") or "-")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, KeyError, ValueError, http.client.HTTPException) as exc:
        raise SystemExit(f"请检查本机 Bridge 和端口。{exc}")

