#!/usr/bin/env python3
"""
Cursor / Codex Hook 极轻量通知 CLI（耗时 < 30ms，Daemon 未启动时静默退出，绝不阻塞 IDE）

用法示例:
  python3 hook_notify.py --tool Cursor --project agent-pet --state waiting --summary "Allow: npm run build"
  python3 hook_notify.py --tool Codex  --project bridge    --state running --summary "Editing main.cpp"
  python3 hook_notify.py --tool Cursor --project agent-pet --state done    --summary "Build passed"
"""
import argparse
import json
import os
import sys
import urllib.request

DAEMON_URL = os.environ.get("AGENTPET_BRIDGE_URL", "http://127.0.0.1:8765/api/hook")


def main():
    p = argparse.ArgumentParser(description="Push AI Agent hook event to AgentPet Bridge")
    p.add_argument("--id", dest="task_id", default=None)
    p.add_argument("--tool", default="Cursor")
    p.add_argument("--project", default=os.path.basename(os.getcwd()))
    p.add_argument("--state", choices=["waiting", "running", "done", "error"], required=True)
    p.add_argument("--summary", default="")
    args = p.parse_args()

    payload = {
        "id": args.task_id or f"{args.tool.lower()}-{args.project}",
        "tool": args.tool,
        "project": args.project,
        "state": args.state,
        "summary": args.summary,
    }
    req = urllib.request.Request(
        DAEMON_URL,
        data=json.dumps(payload, ensure_ascii=False).encode("utf-8"),
        headers={"Content-Type": "application/json"},
        method="POST",
    )
    try:
        with urllib.request.urlopen(req, timeout=0.6) as resp:
            if resp.status == 200:
                print(resp.read().decode("utf-8"))
    except Exception:
        # Daemon 未运行时静默成功退出，不打断 Cursor / Codex 正常工作流
        sys.exit(0)


if __name__ == "__main__":
    main()
