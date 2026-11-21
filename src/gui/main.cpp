// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QSurfaceFormat>

#include "cad2dagmc/gui/main_window.hpp"

int main(int argc, char** argv) {
  QSurfaceFormat fmt;
  fmt.setVersion(3, 3);
  fmt.setProfile(QSurfaceFormat::CoreProfile);
  fmt.setSamples(4);
  QSurfaceFormat::setDefaultFormat(fmt);

  QApplication app(argc, argv);
  app.setApplicationName("cad2dagmc");
  app.setApplicationVersion("0.1.0");

  cad2dagmc::gui::MainWindow win;
  win.show();
  if (argc >= 2) {
    win.open_cad_file(QString::fromLocal8Bit(argv[1]));
  }
  return app.exec();
}
