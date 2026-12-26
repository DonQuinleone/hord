#pragma once

#include <memory>

#include <QQmlEngine>
#include <QQuickWindow>

#include "app/settings.h"
#include "app/switcher.h"
#include "app/workspace.h"

// Opens Hord's window. Returns nothing if it could not be loaded.
std::unique_ptr<QQuickWindow> openWindow(QQmlEngine& engine, Settings& settings, Workspace& workspace, Switcher& switcher,
                                         QVariantMap properties = {});
