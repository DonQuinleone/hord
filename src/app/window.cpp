#include "app/window.h"

#include <QEventLoop>
#include <QQmlComponent>

#include "app/preferences.h"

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
  return std::unique_ptr<QQuickWindow>(window);
}
