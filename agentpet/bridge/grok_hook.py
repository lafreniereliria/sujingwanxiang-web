#!/usr/bin/python3
"""Grok Build desktop -> local AgentPet. No prompts, transcripts, file paths or tool arguments."""
import os
import sys

# The desktop wrapper uses python -I, which excludes the script directory.
if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))

from agentpet_hook import activity, run, task


def event_payload(event, data, client="grok"):
    if data.get("parent_conversation_id") or data.get("subagent_id"):
        return None
    conversation = data.get("conversation_id") or data.get("session_id")
    if not isinstance(conversation, str) or not conversation:
        return None
    roots = data.get("workspace_roots") or []
    root = roots[0] if isinstance(roots, list) and roots else data.get("cwd")
    if event == "beforeSubmitPrompt":
        state, summary = "running", "正在处理"
    elif event == "postToolUse":
        state, summary = "running", activity(data.get("tool_name"))
    elif event == "stop":
        result = {"completed": ("done", "任务已完成"), "error": ("error", "任务出错"),
                  "aborted": ("cancelled", "")}.get(data.get("status"))
        if not result:
            return None
        state, summary = result
    elif event == "sessionEnd":
        state, summary = "closed", ""
    else:
        return None
    if client == "cursor":
        return task("cursor", "Cursor", conversation, root or "Cursor", state, summary)
    return task("grok", "Grok Build", conversation, root or "Grok", state, summary)


if __name__ == "__main__":
    event = sys.argv[1] if len(sys.argv) > 1 else ""
    client = sys.argv[2] if len(sys.argv) > 2 else "grok"
    run(lambda data: event_payload(event, data, client), '{"continue":true}' if event == "beforeSubmitPrompt" else "{}")
