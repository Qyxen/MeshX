# SPDX-License-Identifier: BSD-3-Clause
"""Pure-stdlib BYOK multi-provider tool-calling agent for the MeshX AI Chat tab."""

from __future__ import annotations

import json
import os
from pathlib import Path
import sys
from typing import Any, Callable
import urllib.error
import urllib.request

# Allow direct execution from source tree without PYTHONPATH.
_PKG_PARENT = str(Path(__file__).resolve().parents[1])
if _PKG_PARENT not in sys.path:
    sys.path.insert(0, _PKG_PARENT)

from meshx.gui_bridge import GuiClient, connect_gui  # noqa: E402
from meshx.mcp_tools import SessionStore, build_tool_specs, dispatch_tool  # noqa: E402

_GUI_TOOL_NAMES = {
    "meshx_gui_get_state",
    "meshx_gui_execute",
    "meshx_gui_select",
    "meshx_gui_set_workbench",
    "meshx_gui_screenshot",
    "meshx_inspect_file",
}

_SYSTEM_PROMPT = """You are the built-in MeshX AI Assistant running inside MeshX Desktop (meshx-gui).
Help the user inspect CAD models, prepare DAGMC neutronics (.h5m) and FEM (.exo) models, fix watertightness or overlap issues, and run verification.

Rules:
- Use `meshx_gui_get_state` to inspect loaded volumes, surfaces, materials, selection, and console errors.
- Use `meshx_gui_execute` to run MeshX console commands live in the open 3D GUI viewport. Key commands:
  - `import <path> [unit]` / `py <code>`
  - `heal [tol]` / `imprint [fuzzy] [error|priority|split|ignore]`
  - `delete <vol_id...>` / `select <vol_id...>`
  - `material <glob|id> <mat>` / `bc plane <px> <py> <pz> <nx> <ny> <nz> <kind>` / `graveyard [margin] [thickness]`
  - `facet [defl] [ang] [min] [max] [occt|gmsh]` / `verify [ray_samples]` / `verify_openmc [particles]` / `export <out.h5m>`
  - `fem_mesh` / `fem_refine` / `fem_local_refine [vol_id...]` / `fem_verify`
  - `fit` / `view <iso|front|top>` / `colorby <volume|material|status|bc>` / `clip <off|xy|yz|zx>`
- Prefer running `verify` (or `fem_verify`) after mutating geometry or materials.
- Report exact observed counts, IDs, and errors concisely; never fabricate tool results.
"""


def _strip_additional_props(schema: Any) -> Any:
    """Gemini functionDeclarations reject `additionalProperties` fields."""
    if isinstance(schema, dict):
        out: dict[str, Any] = {}
        for k, v in schema.items():
            if k == "additionalProperties":
                continue
            out[k] = _strip_additional_props(v)
        return out
    if isinstance(schema, list):
        return [_strip_additional_props(x) for x in schema]
    return schema


def chat_tool_specs() -> list[dict[str, Any]]:
    return [t for t in build_tool_specs() if t["name"] in _GUI_TOOL_NAMES]


def _resolve_key(provider: str, explicit_key: str) -> str:
    if explicit_key.strip():
        return explicit_key.strip()
    env_map = {
        "gemini": ("GEMINI_API_KEY", "GOOGLE_API_KEY"),
        "openai": ("OPENAI_API_KEY",),
        "anthropic": ("ANTHROPIC_API_KEY",),
        "ollama": ("OLLAMA_API_KEY",),
    }
    for var in env_map.get(provider, ()):
        val = os.environ.get(var, "").strip()
        if val:
            return val
    return ""


def _http_post_json(
    url: str,
    payload: dict[str, Any],
    headers: dict[str, str],
    timeout: float = 120.0,
) -> dict[str, Any]:
    body = json.dumps(payload).encode("utf-8")
    req = urllib.request.Request(url, data=body, headers=headers, method="POST")
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        err_body = exc.read().decode("utf-8", errors="replace")
        try:
            err_json = json.loads(err_body)
            msg = err_json.get("error", {}).get("message") or err_json.get("message") or err_body
        except Exception:  # noqa: BLE001
            msg = err_body
        raise RuntimeError(f"HTTP {exc.code}: {msg}") from exc
    except urllib.error.URLError as exc:
        raise RuntimeError(f"Network error contacting {url}: {exc.reason}") from exc


def _exec_chat_tool(
    name: str,
    args: dict[str, Any],
    *,
    client: GuiClient | None,
    socket_path: str | None,
    store: SessionStore,
) -> dict[str, Any]:
    if name in ("meshx_inspect_file",):
        return dispatch_tool(store, name, args)
    c = client or connect_gui(socket_path)
    if name == "meshx_gui_get_state":
        return c.get_state()
    if name == "meshx_gui_execute":
        return c.execute_command(
            args.get("command"),
            commands=args.get("commands"),
            wait=bool(args.get("wait", True)),
        )
    if name == "meshx_gui_select":
        return c.select_volumes([int(v) for v in args.get("volume_ids", [])])
    if name == "meshx_gui_set_workbench":
        return c.set_workbench(str(args["workbench"]))
    if name == "meshx_gui_screenshot":
        return c.capture_screenshot(args["path"])
    raise ValueError(f"Unsupported tool: {name}")


def _turn_openai_compat(
    *,
    provider: str,
    model: str,
    api_key: str,
    base_url: str,
    messages: list[dict[str, Any]],
    tools: list[dict[str, Any]],
    exec_fn: Callable[[str, dict[str, Any]], dict[str, Any]],
    emit: Callable[[dict[str, Any]], None],
    max_steps: int,
) -> str:
    url = base_url.rstrip("/") + "/chat/completions"
    headers = {"Content-Type": "application/json"}
    if api_key:
        headers["Authorization"] = f"Bearer {api_key}"
    elif provider == "openai":
        raise RuntimeError("Missing OpenAI API key (set OPENAI_API_KEY or configure Keys/API).")

    oai_tools = [
        {
            "type": "function",
            "function": {
                "name": t["name"],
                "description": t["description"],
                "parameters": t["inputSchema"],
            },
        }
        for t in tools
    ]
    conv: list[dict[str, Any]] = [{"role": "system", "content": _SYSTEM_PROMPT}] + [
        {"role": m["role"], "content": m["content"]} for m in messages
    ]

    for _ in range(max_steps):
        payload: dict[str, Any] = {
            "model": model,
            "messages": conv,
            "tools": oai_tools,
        }
        resp = _http_post_json(url, payload, headers)
        choices = resp.get("choices") or []
        if not choices:
            raise RuntimeError(f"Empty response from {provider}: {resp}")
        msg = choices[0].get("message") or {}
        conv.append(msg)
        tool_calls = msg.get("tool_calls") or []
        if not tool_calls:
            return str(msg.get("content") or "")

        for tc in tool_calls:
            fn = tc.get("function") or {}
            name = str(fn.get("name") or "")
            raw_args = fn.get("arguments") or "{}"
            args = json.loads(raw_args) if isinstance(raw_args, str) else dict(raw_args)
            emit({"event": "tool_call", "name": name, "arguments": args})
            try:
                result = exec_fn(name, args)
            except Exception as exc:  # noqa: BLE001
                result = {"error": str(exc)}
            emit({"event": "tool_result", "name": name, "result": result})
            conv.append(
                {
                    "role": "tool",
                    "tool_call_id": tc.get("id") or name,
                    "content": json.dumps(result),
                }
            )
    raise RuntimeError(f"Stopped after {max_steps} tool steps without a final answer.")


def _turn_gemini(
    *,
    model: str,
    api_key: str,
    base_url: str,
    messages: list[dict[str, Any]],
    tools: list[dict[str, Any]],
    exec_fn: Callable[[str, dict[str, Any]], dict[str, Any]],
    emit: Callable[[dict[str, Any]], None],
    max_steps: int,
) -> str:
    if not api_key:
        raise RuntimeError(
            "Missing Gemini API key (set GEMINI_API_KEY / GOOGLE_API_KEY or configure Keys/API)."
        )
    root = (base_url or "https://generativelanguage.googleapis.com/v1beta").rstrip("/")
    url = f"{root}/models/{model}:generateContent"
    headers = {"Content-Type": "application/json", "x-goog-api-key": api_key}
    decls = [
        {
            "name": t["name"],
            "description": t["description"],
            "parameters": _strip_additional_props(t["inputSchema"]),
        }
        for t in tools
    ]
    contents: list[dict[str, Any]] = []
    for m in messages:
        role = "model" if m["role"] == "assistant" else "user"
        contents.append({"role": role, "parts": [{"text": m["content"]}]})

    for _ in range(max_steps):
        payload = {
            "systemInstruction": {"parts": [{"text": _SYSTEM_PROMPT}]},
            "contents": contents,
            "tools": [{"functionDeclarations": decls}],
        }
        resp = _http_post_json(url, payload, headers)
        cands = resp.get("candidates") or []
        if not cands:
            raise RuntimeError(f"Empty Gemini response: {resp}")
        content = cands[0].get("content") or {}
        parts = content.get("parts") or []
        contents.append({"role": "model", "parts": parts})

        calls = [p["functionCall"] for p in parts if "functionCall" in p]
        if not calls:
            texts = [str(p.get("text") or "") for p in parts if "text" in p]
            return "\n".join(t for t in texts if t).strip()

        fn_parts: list[dict[str, Any]] = []
        for fc in calls:
            name = str(fc.get("name") or "")
            args = dict(fc.get("args") or {})
            emit({"event": "tool_call", "name": name, "arguments": args})
            try:
                result = exec_fn(name, args)
            except Exception as exc:  # noqa: BLE001
                result = {"error": str(exc)}
            emit({"event": "tool_result", "name": name, "result": result})
            fn_parts.append({"functionResponse": {"name": name, "response": result}})
        contents.append({"role": "user", "parts": fn_parts})
    raise RuntimeError(f"Stopped after {max_steps} tool steps without a final answer.")


def _turn_anthropic(
    *,
    model: str,
    api_key: str,
    base_url: str,
    messages: list[dict[str, Any]],
    tools: list[dict[str, Any]],
    exec_fn: Callable[[str, dict[str, Any]], dict[str, Any]],
    emit: Callable[[dict[str, Any]], None],
    max_steps: int,
) -> str:
    if not api_key:
        raise RuntimeError(
            "Missing Anthropic API key (set ANTHROPIC_API_KEY or configure Keys/API)."
        )
    root = (base_url or "https://api.anthropic.com/v1").rstrip("/")
    url = f"{root}/messages"
    headers = {
        "Content-Type": "application/json",
        "x-api-key": api_key,
        "anthropic-version": "2023-06-01",
    }
    ant_tools = [
        {
            "name": t["name"],
            "description": t["description"],
            "input_schema": t["inputSchema"],
        }
        for t in tools
    ]
    conv: list[dict[str, Any]] = [
        {"role": m["role"], "content": m["content"]} for m in messages
    ]

    for _ in range(max_steps):
        payload = {
            "model": model,
            "max_tokens": 4096,
            "system": _SYSTEM_PROMPT,
            "messages": conv,
            "tools": ant_tools,
        }
        resp = _http_post_json(url, payload, headers)
        blocks = resp.get("content") or []
        conv.append({"role": "assistant", "content": blocks})

        uses = [b for b in blocks if b.get("type") == "tool_use"]
        if not uses:
            texts = [str(b.get("text") or "") for b in blocks if b.get("type") == "text"]
            return "\n".join(t for t in texts if t).strip()

        results_content: list[dict[str, Any]] = []
        for u in uses:
            name = str(u.get("name") or "")
            args = dict(u.get("input") or {})
            emit({"event": "tool_call", "name": name, "arguments": args})
            try:
                result = exec_fn(name, args)
            except Exception as exc:  # noqa: BLE001
                result = {"error": str(exc)}
            emit({"event": "tool_result", "name": name, "result": result})
            results_content.append(
                {
                    "type": "tool_result",
                    "tool_use_id": u.get("id") or name,
                    "content": json.dumps(result),
                }
            )
        conv.append({"role": "user", "content": results_content})
    raise RuntimeError(f"Stopped after {max_steps} tool steps without a final answer.")


def run_chat_turn(
    req: dict[str, Any],
    emit: Callable[[dict[str, Any]], None],
    *,
    gui_client: GuiClient | None = None,
) -> str:
    """Run one multi-step tool-calling turn and emit progress events."""
    provider = str(req.get("provider") or "gemini").lower()
    defaults = {
        "gemini": ("gemini-2.5-flash", "https://generativelanguage.googleapis.com/v1beta"),
        "openai": ("gpt-4o-mini", "https://api.openai.com/v1"),
        "ollama": ("qwen2.5-coder:7b", os.environ.get("OLLAMA_BASE_URL", "http://localhost:11434/v1")),
        "anthropic": ("claude-sonnet-4-20250514", "https://api.anthropic.com/v1"),
    }
    if provider not in defaults:
        raise ValueError(f"Unsupported provider '{provider}'")

    def_model, def_url = defaults[provider]
    model = str(req.get("model") or def_model).strip() or def_model
    base_url = str(req.get("base_url") or def_url).strip() or def_url
    api_key = _resolve_key(provider, str(req.get("api_key") or ""))
    socket_path = req.get("socket_path") or os.environ.get("MESHX_GUI_SOCKET")
    max_steps = int(req.get("max_steps") or 12)
    messages = list(req.get("messages") or [])

    if req.get("include_state") and messages and messages[-1].get("role") == "user":
        try:
            st = (gui_client or connect_gui(socket_path)).get_state()
            compact = {
                "workbench": st.get("workbench"),
                "has_geometry": st.get("has_geometry"),
                "has_facets": st.get("has_facets"),
                "watertight": st.get("watertight"),
                "selected_volumes": st.get("selected_volumes"),
                "volumes": st.get("volumes"),
                "surface_count": len(st.get("surfaces") or []),
            }
            messages[-1] = {
                "role": "user",
                "content": f"{messages[-1]['content']}\n\n[Live GUI state]\n```json\n{json.dumps(compact, indent=2)}\n```",
            }
        except Exception:  # noqa: BLE001
            pass

    store = SessionStore()
    tools = chat_tool_specs()
    exec_fn = lambda n, a: _exec_chat_tool(
        n, a, client=gui_client, socket_path=socket_path, store=store
    )

    if provider in ("openai", "ollama"):
        return _turn_openai_compat(
            provider=provider,
            model=model,
            api_key=api_key,
            base_url=base_url,
            messages=messages,
            tools=tools,
            exec_fn=exec_fn,
            emit=emit,
            max_steps=max_steps,
        )
    if provider == "gemini":
        return _turn_gemini(
            model=model,
            api_key=api_key,
            base_url=base_url,
            messages=messages,
            tools=tools,
            exec_fn=exec_fn,
            emit=emit,
            max_steps=max_steps,
        )
    return _turn_anthropic(
        model=model,
        api_key=api_key,
        base_url=base_url,
        messages=messages,
        tools=tools,
        exec_fn=exec_fn,
        emit=emit,
        max_steps=max_steps,
    )


def main() -> int:
    def emit(ev: dict[str, Any]) -> None:
        sys.stdout.write(json.dumps(ev) + "\n")
        sys.stdout.flush()

    raw = sys.stdin.read().strip()
    if not raw:
        emit({"event": "error", "error": "Empty request on stdin"})
        return 1
    try:
        req = json.loads(raw)
        reply = run_chat_turn(req, emit)
        emit({"event": "assistant", "text": reply})
        emit({"event": "done"})
        return 0
    except Exception as exc:  # noqa: BLE001
        emit({"event": "error", "error": str(exc)})
        emit({"event": "done"})
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
