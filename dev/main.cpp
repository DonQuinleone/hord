#include <QDir>
#include <QGuiApplication>
#include <QLockFile>

#include "core/png.h"
#include "development.h"

int main(int argc, char** argv) {
  hord::installPngDecoder();
  // Settings and terminals of its own, starting from a copy of the settings.
  const auto usual = Settings::directory();
  if (!qEnvironmentVariableIsSet("HORD_HOME")) {
    const auto home = usual + "-dev";
    qputenv("HORD_HOME", QFile::encodeName(home));
    QDir().mkpath(home);
    QFile::copy(usual + "/settings.json", home + "/settings.json");
  }
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName("Hord Dev");

  QLockFile lock(Settings::directory() + "/lock");
  lock.setStaleLockTime(0);
  // After a restart, the copy that is closing still has the lock for a moment.
  if (!lock.tryLock(10000)) return 1;

  Settings settings;
  Workspace workspace(&settings);
  Switcher switcher(&workspace, &settings);
  Development development(settings, workspace, switcher);

  QVariantMap place;
  if (const auto numbers = app.arguments().value(1).split(','); numbers.size() == 4) {
    place = {{"x", numbers[0].toInt()}, {"y", numbers[1].toInt()}, {"width", numbers[2].toInt()}, {"height", numbers[3].toInt()}};
  }
  return development.open(place) ? QGuiApplication::exec() : 1;
}
