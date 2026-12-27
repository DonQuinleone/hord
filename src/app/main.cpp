#include <QDir>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>

#include "app/macmenus.h"
#include "app/macnames.h"
#include "app/window.h"
#include "core/png.h"

int main(int argc, char** argv) {
  hord::installPngDecoder();
  QGuiApplication app(argc, argv);
  MacNames names;
  QGuiApplication::installTranslator(&names);
#ifdef Q_OS_MACOS
  tidyMenus();
#endif
  QGuiApplication::setApplicationName("Hord");
  QGuiApplication::setDesktopFileName("hord");

  // Two copies would overwrite each other's projects, so a second one brings
  // the first to the front.
  QDir().mkpath(Settings::directory());
  QLockFile lock(Settings::directory() + "/lock");
  lock.setStaleLockTime(0);
  QDir().mkpath(Session::runDirectory());
  const auto door = Session::runDirectory() + "/app";
  if (!lock.tryLock()) {
    QLocalSocket first;
    first.connectToServer(door);
    first.waitForConnected(1000);
    return 0;
  }

  Settings settings;
  Workspace workspace(&settings);
  Switcher switcher(&workspace, &settings);

  QQmlEngine engine;
  QObject::connect(&engine, &QQmlEngine::quit, &app, &QCoreApplication::quit, Qt::QueuedConnection);
  const auto window = openWindow(engine, settings, workspace, switcher);
  if (!window) return 1;

  QLocalServer server;
  server.setSocketOptions(QLocalServer::UserAccessOption);
  QLocalServer::removeServer(door);
  server.listen(door);
  QObject::connect(&server, &QLocalServer::newConnection, &app, [&] {
    server.nextPendingConnection()->deleteLater();
    window->show();
    window->raise();
    window->requestActivate();
  });
  return QGuiApplication::exec();
}
