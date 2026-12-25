#include <QDir>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

#include "app/macnames.h"
#include "app/settings.h"
#include "app/switcher.h"
#include "app/workspace.h"
#include "core/png.h"

int main(int argc, char** argv) {
  hord::installPngDecoder();
  QGuiApplication app(argc, argv);
  MacNames names;
  QGuiApplication::installTranslator(&names);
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

  QQmlApplicationEngine engine;
  QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.setInitialProperties({{"settings", QVariant::fromValue(&settings)},
                               {"workspace", QVariant::fromValue(&workspace)},
                               {"switcher", QVariant::fromValue(&switcher)},
                               {"guide", Settings::guide()}});
  engine.loadFromModule("Hord", "Main");

  QLocalServer server;
  server.setSocketOptions(QLocalServer::UserAccessOption);
  QLocalServer::removeServer(door);
  server.listen(door);
  QObject::connect(&server, &QLocalServer::newConnection, &app, [&] {
    server.nextPendingConnection()->deleteLater();
    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0))) {
      window->show();
      window->raise();
      window->requestActivate();
    }
  });
  return QGuiApplication::exec();
}
