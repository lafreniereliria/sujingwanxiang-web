"""Dev kit settings are local to the receiving user, outside the project."""
import json
import os
from pathlib import Path
import tempfile

HOME = Path.home() / ".agentpet-devkit"
CONFIG = HOME / "config.json"
ALLOWED = {"AGENTPET_DEVICE", "AGENTPET_CODEX_ACTIVITY", "AGENTPET_CITY",
           "AGENTPET_LAT", "AGENTPET_LON"}


def read_preferences():
    if not CONFIG.is_file():
        return {}
    values = json.loads(CONFIG.read_text(encoding="utf-8-sig"))
    if (not isinstance(values, dict) or set(values) - ALLOWED or
            not all(isinstance(v, str) for v in values.values())):
        raise ValueError("检查 ~/.agentpet-devkit/config.json 的字段，或使用 tools/configure.py")
    return values


def load_preferences():
    for key, value in read_preferences().items():
        os.environ.setdefault(key, value)


def save_preferences(values):
    HOME.mkdir(parents=True, exist_ok=True, mode=0o700)
    with tempfile.NamedTemporaryFile(mode="w", dir=HOME, encoding="utf-8", delete=False) as out:
        json.dump(values, out, indent=2, ensure_ascii=False)
        out.write("\n")
    os.replace(out.name, CONFIG)


def device_serial():
    return os.environ.get("AGENTPET_DEVICE", "").strip() or None

