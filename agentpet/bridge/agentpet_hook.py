#!/usr/bin/python3
"""Local desktop agent notifications. Do not forward raw IDE inputs or decisions."""
import hashlib
import http.client
import json
import os
import sys


ACTIVITY = {
    "Shell": "终端", "Bash": "终端", "run_command": "终端", "exec_command": "终端",
    "Read": "读取文件", "ReadFile": "读取文件", "view_file": "读取文件",
    "Write": "写入文件", "write_to_file": "写入文件",
    "Edit": "编辑文件", "ApplyPatch": "编辑文件", "apply_patch": "编辑文件",
    "replace_file_content": "编辑文件", "multi_replace_file_content": "编辑文件",
    "Grep": "搜索", "Glob": "搜索", "grep_search": "搜索", "find_by_name": "搜索",
    "Task": "子任务",
}


def task(source, tool, session, root, state, summary=""):
    if not isinstance(session, str) or not session.strip():
        return None
    project = os.path.basename(os.path.normpath(root)) if isinstance(root, str) and root else ""
    return {"id": source + "-" + hashlib.sha256(session.encode()).hexdigest()[:24],
            "tool": tool, "project": project[:64] or tool, "state": state, "summary": summary}


def activity(tool_name):
    return "处理中: " + ACTIVITY.get(tool_name, "工具调用")


def codex(data):
    event = data.get("hook_event_name")
    if data.get("agent_id") or data.get("subagent_id"):
        return None
    if event == "UserPromptSubmit":
        state, summary = "running", "正在处理"
    elif event == "PermissionRequest":
        state, summary = "waiting", "等待批准"
    elif event == "PostToolUse":
        state, summary = "running", activity(data.get("tool_name"))
    elif event == "Stop":
        state, summary = "done", "任务已完成"
    elif event in ("Interrupt", "SessionEnd"):
        state, summary = ("cancelled" if event == "Interrupt" else "closed"), ""
    else:
        return None
    return task("codex", "Codex", data.get("session_id"), data.get("cwd"), state, summary)


def antigravity(data):
    event = data.get("hookEventName")
    if event == "PreInvocation":
        # Repeated before every model call. Keep the last tool visible between calls.
        if data.get("invocationNum", 0) != 0:
            return None
        state, summary = "running", "正在处理"
    elif event == "PostToolUse":
        summary = activity((data.get("toolCall") or {}).get("name"))
        state = "running"  # An individual tool failure can still be retried.
    elif event == "Stop":
        reason = data.get("terminationReason")
        if reason == "USER_CANCELED":
            state, summary = "cancelled", ""
        elif data.get("error") or reason in ("ERROR", "MAX_INVOCATIONS", "MAX_FORCED_INVOCATIONS",
                                             "MAX_TOKEN_BUDGET_EXCEEDED"):
            state, summary = "error", "任务出错"
        elif data.get("fullyIdle") is False:
            state, summary = "running", "后台处理中"
        elif reason in ("NO_TOOL_CALL", "TERMINAL_STEP_TYPE", "INJECTED_RESPONSE"):
            state, summary = "done", "任务已完成"
        else:
            state, summary = "closed", ""
    else:
        return None
    roots = data.get("workspacePaths")
    root = roots[0] if isinstance(roots, list) and roots else data.get("cwd")
    return task("antigravity", "Antigravity", data.get("conversationId"), root, state, summary)


def send(payload):
    # No system proxy, environment override or HTTP redirects for IDE events.
    conn = http.client.HTTPConnection("127.0.0.1", 8765, timeout=0.18)
    try:
        body = json.dumps(payload, ensure_ascii=False).encode()
        # Older Bridges treat unknown states as active tasks.
        path = "/api/hook/end" if payload["state"] in ("cancelled", "closed") else "/api/hook"
        conn.request("POST", path, body, {"Content-Type": "application/json"})
        conn.getresponse().close()
    finally:
        conn.close()


def run(adapter, response="{}"):
    try:
        data = json.load(sys.stdin.buffer)
        if isinstance(data, dict):
            payload = adapter(data)
            if payload:
                send(payload)
    except (OSError, ValueError, TypeError, AttributeError, http.client.HTTPException, RecursionError):
        # Offline/invalid events must not interrupt the agent or expose inputs.
        pass
    finally:
        print(response)


if __name__ == "__main__":
    source = sys.argv[1] if len(sys.argv) > 1 else ""
    if source == "codex":
        run(codex)  # No permission decision, including for PermissionRequest.
    elif source == "antigravity":
        run(antigravity, '{"decision":"stop"}' if sys.argv[2:] == ["Stop"] else "{}")
    else:
        print("{}")
