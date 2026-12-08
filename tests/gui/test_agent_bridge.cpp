// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSurfaceFormat>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "meshx/gui/agent_bridge.hpp"
#include "meshx/gui/chat_panel.hpp"
#include "meshx/gui/command_dock.hpp"
#include "meshx/gui/main_window.hpp"

#define BRIDGE_REQUIRE(cond)                                                          \
  do {                                                                                \
    if (!(cond)) {                                                                    \
      throw std::runtime_error(std::string("Requirement failed: ") + #cond +          \
                               " at " + __FILE__ + ":" + std::to_string(__LINE__));   \
    }                                                                                 \
  } while (false)

namespace {

QJsonObject rpc_call(const QString& sock_path,
                     int id,
                     const QString& method,
                     const QJsonObject& params = {}) {
  QLocalSocket sock;
  sock.connectToServer(sock_path);
  QElapsedTimer conn_timer;
  conn_timer.start();
  while (sock.state() != QLocalSocket::ConnectedState && conn_timer.elapsed() < 3000) {
    QCoreApplication::processEvents();
  }
  BRIDGE_REQUIRE(sock.state() == QLocalSocket::ConnectedState);

  QJsonObject req;
  req[QStringLiteral("id")] = id;
  req[QStringLiteral("method")] = method;
  req[QStringLiteral("params")] = params;
  sock.write(QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n');
  sock.flush();

  QByteArray buf;
  QElapsedTimer wait_timer;
  wait_timer.start();
  while (!buf.contains('\n') && wait_timer.elapsed() < 15000) {
    QCoreApplication::processEvents();
    buf.append(sock.readAll());
  }
  BRIDGE_REQUIRE(buf.contains('\n'));
  const QByteArray line = buf.left(buf.indexOf('\n')).trimmed();
  const auto doc = QJsonDocument::fromJson(line);
  BRIDGE_REQUIRE(doc.isObject());
  return doc.object();
}

}  // namespace

int main(int argc, char** argv) {
  QSurfaceFormat fmt;
  fmt.setVersion(3, 3);
  fmt.setProfile(QSurfaceFormat::CoreProfile);
  QSurfaceFormat::setDefaultFormat(fmt);

  const auto tmp_dir = std::filesystem::temp_directory_path() / "meshx_agent_bridge_test";
  std::filesystem::create_directories(tmp_dir);
  const auto sock_file = tmp_dir / "bridge_test.sock";
  const auto stl_path = tmp_dir / "tet.stl";
  qputenv("MESHX_GUI_SOCKET", QByteArray::fromStdString(sock_file.string()));

  {
    FILE* f = std::fopen(stl_path.string().c_str(), "w");
    BRIDGE_REQUIRE(f != nullptr);
    std::fputs(
        "solid tet\n"
        "facet normal 0 0 -1\n outer loop\n  vertex 0 0 0\n  vertex 0 1 0\n  vertex 1 0 0\n endloop\nendfacet\n"
        "facet normal 0 -1 0\n outer loop\n  vertex 0 0 0\n  vertex 1 0 0\n  vertex 0 0 1\n endloop\nendfacet\n"
        "facet normal -1 0 0\n outer loop\n  vertex 0 0 0\n  vertex 0 0 1\n  vertex 0 1 0\n endloop\nendfacet\n"
        "facet normal 1 1 1\n outer loop\n  vertex 1 0 0\n  vertex 0 1 0\n  vertex 0 0 1\n endloop\nendfacet\n"
        "endsolid tet\n",
        f);
    std::fclose(f);
  }

  QApplication app(argc, argv);
  meshx::gui::MainWindow win;
  BRIDGE_REQUIRE(win.agent_bridge() != nullptr);
  BRIDGE_REQUIRE(win.agent_bridge()->is_listening());
  const QString sp = win.agent_bridge()->socket_path();

  // 1. ping
  const QJsonObject ping_resp = rpc_call(sp, 1, QStringLiteral("ping"));
  BRIDGE_REQUIRE(ping_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(ping_resp.value(QStringLiteral("result")).toObject().value(QStringLiteral("pong")).toBool());

  // 2. Async import via execute_command(wait=true)
  QJsonObject imp_params;
  imp_params[QStringLiteral("command")] =
      QStringLiteral("import \"") + QString::fromStdString(stl_path.string()) + QStringLiteral("\"");
  imp_params[QStringLiteral("wait")] = true;
  const QJsonObject imp_resp = rpc_call(sp, 2, QStringLiteral("execute_command"), imp_params);
  BRIDGE_REQUIRE(imp_resp.value(QStringLiteral("ok")).toBool());
  const QJsonObject imp_res = imp_resp.value(QStringLiteral("result")).toObject();
  BRIDGE_REQUIRE(imp_res.value(QStringLiteral("task_ok")).toBool());
  BRIDGE_REQUIRE(imp_res.value(QStringLiteral("state")).toObject().value(QStringLiteral("volumes")).toArray().size() == 1);

  // 3. Synchronous command (`material`) + state check
  QJsonObject mat_params;
  mat_params[QStringLiteral("command")] = QStringLiteral("material * tungsten");
  const QJsonObject mat_resp = rpc_call(sp, 3, QStringLiteral("execute_command"), mat_params);
  BRIDGE_REQUIRE(mat_resp.value(QStringLiteral("ok")).toBool());
  const auto vols = mat_resp.value(QStringLiteral("result"))
                        .toObject()
                        .value(QStringLiteral("state"))
                        .toObject()
                        .value(QStringLiteral("volumes"))
                        .toArray();
  BRIDGE_REQUIRE(vols.size() == 1);
  BRIDGE_REQUIRE(vols.at(0).toObject().value(QStringLiteral("material")).toString() == QStringLiteral("tungsten"));

  // 4. select_volumes + set_workbench
  QJsonObject sel_params;
  sel_params[QStringLiteral("volume_ids")] = QJsonArray{1};
  const QJsonObject sel_resp = rpc_call(sp, 4, QStringLiteral("select_volumes"), sel_params);
  BRIDGE_REQUIRE(sel_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(sel_resp.value(QStringLiteral("result"))
                     .toObject()
                     .value(QStringLiteral("selected_volumes"))
                     .toArray()
                     .contains(1));

  QJsonObject wb_params;
  wb_params[QStringLiteral("workbench")] = QStringLiteral("fem");
  const QJsonObject wb_resp = rpc_call(sp, 5, QStringLiteral("set_workbench"), wb_params);
  BRIDGE_REQUIRE(wb_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(wb_resp.value(QStringLiteral("result")).toObject().value(QStringLiteral("workbench")).toString() == QStringLiteral("fem"));

  // Switch back to DAGMC
  wb_params[QStringLiteral("workbench")] = QStringLiteral("dagmc");
  rpc_call(sp, 6, QStringLiteral("set_workbench"), wb_params);

  // 5. Unknown method yields ok=false cleanly
  const QJsonObject err_resp = rpc_call(sp, 7, QStringLiteral("no_such_method"));
  BRIDGE_REQUIRE(!err_resp.value(QStringLiteral("ok")).toBool());

  // 6. Verify AI Chat tab in bottom CommandDockWidget
  BRIDGE_REQUIRE(win.command_dock() != nullptr);
  auto* chat = win.command_dock()->chat_panel();
  BRIDGE_REQUIRE(chat != nullptr);
  BRIDGE_REQUIRE(chat->bridge_socket() == sp);
  chat->set_provider(QStringLiteral("openai"));
  BRIDGE_REQUIRE(chat->provider() == QStringLiteral("openai"));
  BRIDGE_REQUIRE(!chat->model().isEmpty());
  chat->set_provider(QStringLiteral("ollama"));
  BRIDGE_REQUIRE(chat->provider() == QStringLiteral("ollama"));
  chat->set_provider(QStringLiteral("anthropic"));
  BRIDGE_REQUIRE(chat->provider() == QStringLiteral("anthropic"));
  chat->set_provider(QStringLiteral("gemini"));
  BRIDGE_REQUIRE(chat->provider() == QStringLiteral("gemini"));

  std::puts("GUI AgentBridge tests PASSED!");
  return 0;
}
