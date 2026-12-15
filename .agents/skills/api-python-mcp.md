# Skill: C API, Python SDK & MCP Server

**Scope:** `include/meshx/api/`, `src/api/`, `python/meshx/`, `src/cli/`

## Architecture Boundary
- `meshx::api::Project` and `ProjectSnapshot` are the sole public C++ facade (`ADR-7`).
- Never let OpenCASCADE (`TopoDS_*`, `BRep*`, `Handle(...)`) or NetCDF types cross `include/meshx/api/` into `cli`, `gui`, or `python`.
- Internal `api` helpers belong in `include/meshx/api/` (never `src/api/*.hpp`).

## Extending C ABI & Python Bindings
Keep these three layers synchronized whenever adding or changing API operations:
1. **C ABI header:** `include/meshx/api/c_api.h` using plain C structs/handles (`mx_project_t`) and `mx_status_t`.
2. **C ABI implementation:** `src/api/c_api.cpp` or `src/api/c_api_agent.cpp`, converting C++ `Result<T>` errors into `mx_status_t` + `mx_last_error`.
3. **Python ctypes wrapper:** `python/meshx/project.py` (`argtypes`, `restype`, UTF-8 bytes handling).
4. **MCP / Agent exposure (when useful):** register tool spec and dispatcher in `python/meshx/mcp_tools.py`.

## Mandatory Build/Test Gotcha (`EXP-008`)
- Python tests (`python_api_tests`, `mcp_server_tests`) dynamically load `libmeshx_c.so` via `MESHX_LIB`. Always rebuild `meshx_c` (and `meshx` CLI for `mcp_server_tests`) before running Python/MCP tests.

## MCP Server, Runtime Agent Instructions & GUI Bridge
- **Server & schemas:** `python/meshx/mcp_server.py` (`meshx-mcp` / `python3 -m meshx.mcp_server`) exposes JSON-RPC 2.0 stdio tools from `python/meshx/mcp_tools.py` (`SessionStore` + `meshx_gui_*` live-GUI tools) plus `_INSTRUCTIONS_TEXT` / `meshx_get_cookbook` (`python/meshx/pycad_introspect.py`) that teach runtime agents Paramak, ParaStell, and `set-script` conventions.
- **GUI bridge (`gui_bridge.py` / `AgentBridge`):** Live `meshx-gui` instances listen on `MESHX_GUI_SOCKET` (or register in `<tmp>/meshx-gui-<uid>/sessions.json` for `meshx_gui_discover` / `meshx-gui-ctl`). Updating commands in `AgentBridge` requires keeping `python/meshx/gui_bridge.py`, `mcp_tools.py`, and `tests/gui/test_agent_bridge.cpp` in sync.
- **Client config sync:** `python/meshx/cli_setup.py` registers the `meshx` MCP entry (`MESHX_LIB`, `PYTHONPATH`, `MESHX_GUI_SOCKET`) for Codex CLI, Gemini CLI, and Claude Code; `src/gui/vscode_bridge.cpp` writes `.vscode/mcp.json` and calls `cli_setup.py`. Always test with isolated `HOME`/`XDG_CONFIG_HOME` (`EXP-005`).
