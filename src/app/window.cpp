#include "app/window.h"

#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QScreen>
#include <QTimer>

#include "app/preferences.h"

namespace {

constexpr int kSettled = 300;

// Shows the window as the settings ask, and remembers where it goes.
void place(QQuickWindow* window, const Settings& settings, Workspace& workspace) {
  const auto last = workspace.window();
  const QRect frame(last["x"].toInt(), last["y"].toInt(), last["width"].toInt(), last["height"].toInt());
  const auto screens = QGuiApplication::screens();
  if (!frame.isEmpty() && std::any_of(screens.begin(), screens.end(), [&](const QScreen* screen) {
        const auto seen = screen->availableGeometry().intersected(frame);
        return seen.width() > frame.width() / 2 && seen.height() > frame.height() / 2;
      })) {
    window->setGeometry(frame);
  }
  const auto state = settings.window() == "last" ? last["state"].toString() : settings.window();
  if (state == "maximised") window->showMaximized();
  else if (state == "full-screen") window->showFullScreen();
  else window->show();

  // Changes of state arrive on either side of the changes of size they cause.
  auto* settled = new QTimer(window);
  settled->setSingleShot(true);
  settled->setInterval(kSettled);
  QObject::connect(settled, &QTimer::timeout, window, [=, &workspace] {
    auto now = workspace.window();
    const auto states = window->windowStates();
    if (!window->isVisible() || states & Qt::WindowMinimized) return;
    now["state"] = states & Qt::WindowFullScreen ? "full-screen" : states & Qt::WindowMaximized ? "maximised" : "normal";
    if (now["state"] == "normal") {
      now["x"] = window->x();
      now["y"] = window->y();
      now["width"] = window->width();
      now["height"] = window->height();
    }
    workspace.setWindow(now);
  });
  const auto changed = [settled] { settled->start(); };
  QObject::connect(window, &QWindow::xChanged, settled, changed);
  QObject::connect(window, &QWindow::yChanged, settled, changed);
  QObject::connect(window, &QWindow::widthChanged, settled, changed);
  QObject::connect(window, &QWindow::heightChanged, settled, changed);
  QObject::connect(window, &QWindow::windowStateChanged, settled, changed);
}

}  // namespace

std::unique_ptr<QQuickWindow> openWindow(QQmlEngine& engine, Settings& settings, Workspace& workspace, Switcher& switcher,
                                         QVariantMap properties) {
  // Loading in the ordinary way can hang: Qt's loader thread needs this thread
  // to set up a plugin while this thread is blocked waiting for the loader.
  QQmlComponent component(&engine);
  QEventLoop loaded;
  QObject::connect(&component, &QQmlComponent::statusChanged, &loaded, &QEventLoop::quit);
  component.loadFromModule("Hord", "Main", QQmlComponent::Asynchronous);
  while (component.isLoading()) loaded.exec();
  properties["settings"] = QVariant::fromValue(&settings);
  properties["workspace"] = QVariant::fromValue(&workspace);
  properties["switcher"] = QVariant::fromValue(&switcher);
  auto preferences = std::make_unique<Preferences>(&settings, &workspace);
  properties["preferences"] = QVariant::fromValue(preferences.get());
  properties["guide"] = Settings::guide();
  std::unique_ptr<QObject> object(component.createWithInitialProperties(properties));
  for (const auto& error : component.errors()) qWarning("%s", qPrintable(error.toString()));
  auto* window = qobject_cast<QQuickWindow*>(object.get());
  if (window) object.release();
  if (window) preferences.release()->setParent(window);
  if (window) place(window, settings, workspace);
  return std::unique_ptr<QQuickWindow>(window);
}
