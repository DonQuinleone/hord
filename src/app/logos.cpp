#include "app/logos.h"

#include <QFile>
#include <QHash>
#include <QRegularExpression>

QByteArray Logos::file(const QString& name) {
  QFile file(":/logos/" + name + ".svg");
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QStringList Logos::shapes(const QString& name) {
  static QHash<QString, QStringList> known;
  if (const auto it = known.constFind(name); it != known.cend()) return *it;
  static const QRegularExpression shape("<path[^>]*?\\sd=\"([^\"]+)\"");
  QStringList result;
  for (auto it = shape.globalMatch(QString::fromUtf8(file(name))); it.hasNext();) result.append(it.next().captured(1));
  known.insert(name, result);
  return result;
}
