#pragma once

#include <QColor>
#include <QList>
#include <QString>
#include <QVariantMap>

#include "core/terminal.h"

struct Theme {
  QString name;
  hord::Colours terminal;
  // The colours of everything around the terminal, by the name QML uses.
  QVariantMap window;
  QVariantList projects;

  // Hord's own first, then the rest by name.
  static const QList<Theme>& all();
  // Nothing when there is no such theme.
  static const Theme* find(const QString& name);
  static double contrast(const QColor& a, const QColor& b);
};
