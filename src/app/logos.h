#pragma once

#include <QByteArray>
#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

// The logos of the AI tools that Hord knows, each a 24 by 24 drawing in one colour.
class Logos : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_SINGLETON

 public:
  // The SVG file, or nothing when there is no such logo.
  static QByteArray file(const QString& name);
  // The shapes in it, in the order to fill them.
  Q_INVOKABLE static QStringList shapes(const QString& name);
};
