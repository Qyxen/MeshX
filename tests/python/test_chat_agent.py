# SPDX-License-Identifier: BSD-3-Clause
"""Tests for pure-stdlib BYOK multi-provider tool-calling in meshx.chat_agent."""

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "python"))

from meshx.chat_agent import _strip_additional_props, chat_tool_specs, run_chat_turn  # noqa: E402
from meshx.gui_bridge import GuiClient  # noqa: E402


def _start_mock_gui(sock_path: Path):
    srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    srv.bind(str(sock_path))
    srv.listen(8)
    stop = threading.Event()
    executed: list[str] = []

    def loop():
        srv.settimeout(0.05)
        while not stop.is_set():
            try:
                conn, _ = srv.accept()
            except TimeoutError:
                continue
            with conn:
                req = json.loads(conn.recv(65536).decode("utf-8").strip())
                m = req["method"]
                p = req.get("params") or {}
                res = {"volumes": [{"id": 1, "name": "fw", "material": "steel"}]}
                if m == "execute_command":
                    executed.append(str(p.get("command") or ""))
                    res = {"command": executed[-1], "task_ok": True, "output": "[OK]"}
                conn.sendall((json.dumps({"id": req["id"], "ok": True, "result": res}) + "\n").encode())

    t = threading.Thread(target=loop, daemon=True)
    t.start()
    return srv, stop, t, executed


def test_schema_strip_and_missing_keys():
    for spec in chat_tool_specs():
        cleaned = _strip_additional_props(spec["inputSchema"])
        assert "additionalProperties" not in json.dumps(cleaned)

    # Without keys, cloud providers fail fast with actionable error before networking
    for prov in ("gemini", "openai", "anthropic"):
        try:
            run_chat_turn(
                {"provider": prov, "api_key": "", "messages": [{"role": "user", "content": "hi"}]},
                lambda _e: None,
            )
            raise AssertionError(f"Expected missing-key error for {prov}")
        except RuntimeError as exc:
            assert "API key" in str(exc)


def test_all_providers_tool_loop():
    turn_counts = {"gemini": 0, "openai": 0, "anthropic": 0}
    seen_headers: dict[str, str] = {}

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):  # noqa: ANN002
            return

        def do_POST(self):  # noqa: N802
            length = int(self.headers.get("Content-Length", "0"))
            body = json.loads(self.rfile.read(length).decode("utf-8"))

            if ":generateContent" in self.path:
                seen_headers["gemini"] = self.headers.get("x-goog-api-key", "")
                turn_counts["gemini"] += 1
                if turn_counts["gemini"] == 1:
                    resp = {
                        "candidates": [{
                            "content": {
                                "parts": [{"functionCall": {"name": "meshx_gui_execute", "args": {"command": "verify 1000"}}}]
                            }
                        }]
                    }
                else:
                    assert any(
                        "functionResponse" in p for p in body["contents"][-1]["parts"]
                    )
                    resp = {"candidates": [{"content": {"parts": [{"text": "Verified OK (gemini)."}]}}]}
            elif self.path.endswith("/chat/completions"):
                seen_headers["openai"] = self.headers.get("Authorization", "")
                turn_counts["openai"] += 1
                if turn_counts["openai"] == 1:
                    resp = {
                        "choices": [{
                            "message": {
                                "role": "assistant",
                                "tool_calls": [{
                                    "id": "call_1",
                                    "type": "function",
                                    "function": {
                                        "name": "meshx_gui_execute",
                                        "arguments": json.dumps({"command": "facet"}),
                                    },
                                }],
                            }
                        }]
                    }
                else:
                    assert body["messages"][-1]["role"] == "tool"
                    resp = {"choices": [{"message": {"role": "assistant", "content": "Faceted OK (openai/ollama)."}}]}
            elif self.path.endswith("/messages"):
                seen_headers["anthropic"] = self.headers.get("x-api-key", "")
                turn_counts["anthropic"] += 1
                if turn_counts["anthropic"] == 1:
                    resp = {
                        "content": [{
                            "type": "tool_use",
                            "id": "tu_1",
                            "name": "meshx_gui_execute",
                            "input": {"command": "heal"},
                        }]
                    }
                else:
                    assert body["messages"][-1]["content"][0]["type"] == "tool_result"
                    resp = {"content": [{"type": "text", "text": "Healed OK (anthropic)."}]}
            else:
                self.send_response(404)
                self.end_headers()
                return

            raw = json.dumps(resp).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

    http = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    http_thread = threading.Thread(target=http.serve_forever, daemon=True)
    http_thread.start()
    base = f"http://127.0.0.1:{http.server_address[1]}"

    with tempfile.TemporaryDirectory() as tmp:
        sock_path = Path(tmp) / "gui.sock"
        srv, stop, gui_t, executed = _start_mock_gui(sock_path)
        events: list[dict] = []
        client = GuiClient(sock_path)
        try:
            # 1. Gemini
            turn_counts["gemini"] = 0
            out = run_chat_turn(
                {
                    "provider": "gemini",
                    "model": "gemini-2.5-flash",
                    "api_key": "gem-test-key",
                    "base_url": base,
                    "include_state": True,
                    "messages": [{"role": "user", "content": "verify model"}],
                },
                events.append,
                gui_client=client,
            )
            assert out == "Verified OK (gemini)."
            assert seen_headers["gemini"] == "gem-test-key"

            # 2. Ollama (no key required)
            turn_counts["openai"] = 0
            out = run_chat_turn(
                {
                    "provider": "ollama",
                    "model": "qwen2.5-coder:7b",
                    "base_url": base,
                    "messages": [{"role": "user", "content": "facet model"}],
                },
                events.append,
                gui_client=client,
            )
            assert out == "Faceted OK (openai/ollama)."

            # 3. OpenAI (with key)
            turn_counts["openai"] = 0
            out = run_chat_turn(
                {
                    "provider": "openai",
                    "model": "gpt-4o-mini",
                    "api_key": "sk-test",
                    "base_url": base,
                    "messages": [{"role": "user", "content": "facet model"}],
                },
                events.append,
                gui_client=client,
            )
            assert out == "Faceted OK (openai/ollama)."
            assert seen_headers["openai"] == "Bearer sk-test"

            # 4. Anthropic via CLI subprocess stdin/stdout streaming
            proc = subprocess.run(
                [sys.executable, str(REPO_ROOT / "python" / "meshx" / "chat_agent.py")],
                input=json.dumps({
                    "provider": "anthropic",
                    "model": "claude-sonnet-4-20250514",
                    "api_key": "ant-test",
                    "base_url": base,
                    "socket_path": str(sock_path),
                    "messages": [{"role": "user", "content": "heal model"}],
                }),
                text=True,
                capture_output=True,
                check=True,
            )
            ev_lines = [json.loads(line) for line in proc.stdout.strip().splitlines()]
            assert any(e.get("event") == "tool_call" and e.get("name") == "meshx_gui_execute" for e in ev_lines)
            assert any(e.get("event") == "assistant" and "Healed OK" in e.get("text", "") for e in ev_lines)
            assert ev_lines[-1]["event"] == "done"
            assert seen_headers["anthropic"] == "ant-test"

            assert executed == ["verify 1000", "facet", "facet", "heal"]
            print("Multi-provider BYOK chat agent tests PASSED!")
        finally:
            stop.set()
            gui_t.join(timeout=2)
            srv.close()
            http.shutdown()
            http.server_close()


if __name__ == "__main__":
    test_schema_strip_and_missing_keys()
    test_all_providers_tool_loop()
