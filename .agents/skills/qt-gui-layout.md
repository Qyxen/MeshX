# Skill: Qt6 Desktop GUI, Terminal & AgentBridge

**Scope:** `include/meshx/gui/`, `src/gui/`, `resources/styles/app.qss`, `tests/gui/`

## Layout & Initialization Rules
- **Init order:** `MainWindow` runs `setup_menus_and_toolbar()` before `setup_docks()` and `setup_workbench_ui()`. Connect menu `QAction`s to `MainWindow` slots; never capture uninitialized dock pointers.
- **Dock & split-window sizing (`EXP-002`):**
  - `PipelineDock` (`pipe_dock_`) has `minimumWidth(285)` and default `295` px; `ExplorerDock` (`tree_dock_`) has `minimumWidth(200)` and default `305` px; `MainWindow` has `minimumSize(720, 520)`.
  - Inside `PipelineDock`, always use `configure_compact_combo()`, `configure_field_spin()`, and `make_compact_form_layout()` from `meshx/gui/ui_components.hpp`. Never call `adjustSize()` on `CollapsibleCard` (activate parent layout instead).
  - Keep `MainToolBar` (`22x22` icons) and `status_msg_lbl_` (`minimumWidth(0)`, `QSizePolicy::Ignored`) shrinkable for half-screen splits.
- **Theme hygiene:** Zero literal `"#RRGGBB"` hex colors in `src/gui/` or `include/meshx/gui/` outside `src/gui/design_tokens.cpp`. Use `@token@` placeholders in `resources/styles/app.qss`. Never use `QInputDialog`.
- **Qt `AUTOMOC`:** Register every new `include/meshx/gui/*.hpp` with `Q_OBJECT` on `meshx_gui_lib` in `CMakeLists.txt`.

## PTY Terminal, MCP Sync & AgentBridge
- **`AgentBridge` (`src/gui/agent_bridge.cpp`):** Exposes the running window over a UNIX-domain JSON-RPC socket (`MESHX_GUI_SOCKET`, or auto-registered in `sessions.json`). Keep JSON commands/fields synchronized with `python/meshx/gui_bridge.py`, `python/meshx/mcp_tools.py`, and `tests/gui/test_agent_bridge.cpp` (see `api-python-mcp.md`).
- **MCP & CLI wiring (`src/gui/vscode_bridge.cpp`, `src/gui/terminal_panel.cpp`):** `sync_cli_mcp_configs()` invokes `python3 -m meshx.cli_setup`, `sync_vscode_workspace_mcp()` writes `.vscode/mcp.json`, and `TerminalPanel` injects `MESHX_GUI_SOCKET`, `MESHX_LIB`, `PYTHONPATH`, and `meshx-gui-ctl` / MCP wrappers on `PATH` when the Terminal tab starts (not at `MainWindow` construction).
- **`TerminalCanvasWidget::event()` (`EXP-009`):** Accept `QEvent::ShortcutOverride` (except `F12`) so single-key shortcuts (`F`, `W`, `X`, `T`, `Esc`, `Delete`) do not hijack CLI agents/shells.
- **Linux PTY `EIO` (`EXP-004`):** Always flush buffered read bytes into `vt_screen` before calling `stop_process()` when the PTY slave closes.
- **Non-disruptive `set_script` (`EXP-009`):** Default `show_tab=false`; check `command_dock_->is_terminal_active()` before switching away from Terminal.
- **Destructor safety:** Disconnect child workers/process signals before teardown.

## Headless Testing (`EXP-003`, `EXP-005`)
- Under `QT_QPA_PLATFORM=offscreen`, `MainWindow::show()` triggers a `QOpenGLWidget` FBO segfault. Use `win.resize(...)` + `(void)win.grab(); QApplication::processEvents();` instead, and verify desktop font rendering with `QT_QPA_PLATFORM=xcb` / `xvfb-run` when `DISPLAY` is available.
- Isolate `HOME` and `XDG_CONFIG_HOME` in temp directories when testing `MainWindow` or `AgentBridge` so tests never touch user config.
