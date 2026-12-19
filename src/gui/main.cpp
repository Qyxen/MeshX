// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QSurfaceFormat>

#include "meshx/gui/main_window.hpp"

int main(int argc, char** argv) {
  QSurfaceFormat fmt;
  fmt.setVersion(3, 3);
  fmt.setProfile(QSurfaceFormat::CoreProfile);
  fmt.setDepthBufferSize(24);
  fmt.setStencilBufferSize(8);
  fmt.setSamples(4);
  QSurfaceFormat::setDefaultFormat(fmt);

  QApplication app(argc, argv);
  app.setApplicationName("meshx");
  app.setApplicationVersion("0.1.0");

  meshx::gui::MainWindow win;
  win.show();
  if (argc >= 2) {
    win.open_cad_file(QString::fromLocal8Bit(argv[1]));
  }
  return app.exec();
}
