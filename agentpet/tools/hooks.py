"""Print a local hook fragment. Only the explicit Codex install/remove options write settings."""
import argparse
import json
import os
from pathlib import Path
import shlex
import stat
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CODEX = ("UserPromptSubmit", "PermissionRequest", "PostToolUse", "Stop", "Interrupt", "SessionEnd")
CURSOR = ("beforeSubmitPrompt", "postToolUse", "stop", "sessionEnd")


def command(script, *args):
    argv = [sys.executable, "-I", str(ROOT / "bridge" / script), *args]
    if any("\n" in v or "\r" in v for v in argv):
        raise ValueError("工程路径包含换行")
    if os.name == "nt":
        if any(c in item for c in "%!&|<>^$" for item in argv):
            raise ValueError("请在不含 shell 特殊字符的路径中生成 Windows 配置")
        return subprocess.list2cmdline(argv)
    return shlex.join(argv)


def fragment(name):
    def action(*extra):
        return dict(type="command", command=command("agentpet_hook.py", name, *extra), timeout=2)
    if name == "codex":
        return {"hooks": {event: [{"hooks": [action()]}] for event in CODEX}}
    if name == "antigravity":
        return {"AgentPet": {"enabled": True, "PreInvocation": [action()],
                             "PostToolUse": [{"matcher": "*", "hooks": [action()]}],
                             "Stop": [action("Stop")]}}
    return {"version": 1, "hooks": {event: [{"command": command("grok_hook.py", event, name),
                                            "timeout": 2}] for event in CURSOR}}


def edit(data, remove):
    if not isinstance(data, dict) or not isinstance(data.get("hooks", {}), dict):
        raise ValueError("不支持此 hooks.json 结构，请手动合并")
    if remove and "hooks" not in data:
        return
    groups = data.setdefault("hooks", {})
    for event, required in fragment("codex")["hooks"].items():
        entries = groups.get(event, [])
        if not isinstance(entries, list):
            raise ValueError(f"{event} 结构不兼容，请手工检查")
        own = required[0]
        if remove:
            if own in entries:
                entries.remove(own)
                if not entries:
                    groups.pop(event)
        elif own not in entries:
            if "agentpet_hook.py" in json.dumps(entries):
                raise ValueError(f"{event} 已有不同路径或参数的 AgentPet 命令，请手动核对")
            groups.setdefault(event, []).append(own)


def unique_keys(pairs):
    obj = dict(pairs)
    if len(obj) != len(pairs):
        raise ValueError("文件中有重复键，请先人工检查")
    return obj


def update_codex(file, remove):
    if file.is_symlink():
        raise ValueError("hooks.json 是链接，请手动合并")
    raw = file.read_bytes() if file.exists() else None
    data = json.loads(raw.decode("utf-8-sig"), object_pairs_hook=unique_keys) if raw is not None else {}
    before = json.dumps(data)
    edit(data, remove)
    if before == json.dumps(data):
        print("无需修改。")
        return
    file.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    if raw is not None:
        with tempfile.NamedTemporaryFile(dir=file.parent, prefix="hooks.agentpet-", suffix=".bak", delete=False) as out:
            out.write(raw)
            print("原配置本机备份", out.name)
    with tempfile.NamedTemporaryFile(dir=file.parent, delete=False) as temp:
        temp.write((json.dumps(data, ensure_ascii=False, indent=2) + "\n").encode())
    tmp = Path(temp.name)
    try:
        if file.is_symlink() or (file.read_bytes() if file.exists() else None) != raw:
            raise ValueError("配置在操作期间发生变化，已中止")
        if raw is not None and os.name != "nt":
            tmp.chmod(stat.S_IMODE(file.stat().st_mode) & 0o600)
        os.replace(tmp, file)
    finally:
        tmp.unlink(missing_ok=True)
    print("已移除本路径匹配的命令。" if remove else "已合并。请在 Codex 中核对六条命令，再自行确认信任。")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("client", choices=("codex", "antigravity", "grok", "cursor"))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--install", action="store_true", help="Merge six entries into user Codex hooks, without granting trust")
    mode.add_argument("--remove", action="store_true", help="Remove only identical entries from this path")
    args = parser.parse_args()
    if not (args.install or args.remove):
        print(json.dumps(fragment(args.client), indent=2, ensure_ascii=False))
        return
    if args.client != "codex":
        parser.error("仅 Codex 支持合并。其他客户端请先预览再手动合并。")
    update_codex(Path.home() / ".codex" / "hooks.json", args.remove)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as exc:
        raise SystemExit(str(exc))

