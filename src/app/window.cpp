#include "app/window.h"

#include <QEventLoop>
#include <QQmlComponent>

std::unique_ptr<QQuickWindow> openWindow(QQmlEngine& engine, Settings& settings, Workspace& workspace, Switcher& switcher) {
  // Loading in the ordinary way can hang: Qt's loader thread needs this thread
  // to set up a plugin while this thread is blocked waiting for the loader.
  QQmlComponent component(&engine);
  QEventLoop loaded;
  QObject::connect(&component, &QQmlComponent::statusChanged, &loaded, &QEventLoop::quit);
  component.loadFromModule("Hord", "Main", QQmlComponent::Asynchronous);
  while (component.isLoading()) loaded.exec();
  std::unique_ptr<QObject> object(component.createWithInitialProperties({{"settings", QVariant::fromValue(&settings)},
                                                                         {"workspace", QVariant::fromValue(&workspace)},
                                                                         {"switcher", QVariant::fromValue(&switcher)},
                                                                         {"guide", Settings::guide()}}));
  for (const auto& error : component.errors()) qWarning("%s", qPrintable(error.toString()));
  auto* window = qobject_cast<QQuickWindow*>(object.get());
  if (window) object.release();
  return std::unique_ptr<QQuickWindow>(window);
}
