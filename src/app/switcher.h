#pragma once

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

#include "app/workspace.h"

QString lineCount(int lines);

// The rows of the search box: open terminals, hosts, new terminals and actions,
// or the choices for one action.
class Switcher : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("")
  Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
  Q_PROPERTY(QString choice READ choice NOTIFY choiceChanged)
  // The row of the project list that a choice is for, or -1 for what is open.
  Q_PROPERTY(int row MEMBER row_)
  Q_PROPERTY(int current READ current WRITE setCurrent NOTIFY currentChanged)

 public:
  enum Role { SectionRole = Qt::UserRole, NameRole, IconRole, MetaRole, ColourRole };

  Switcher(Workspace* workspace, Settings* settings, QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  QString query() const { return query_; }
  void setQuery(const QString& query);
  QString choice() const { return choice_; }
  int current() const { return current_; }
  void setCurrent(int row);

  // Shows everything, or only the choices for one of these: "commands", "links", "paste",
  // "theme", "dark-theme", "light-theme", "keymap", "font", "hosts",
  // "keep-running", "move-terminal" or "project-colour".
  Q_INVOKABLE void open(const QString& choice = {}, const QVariantList& commands = {});
  Q_INVOKABLE void close();
  Q_INVOKABLE void step(int by);
  Q_INVOKABLE void activate(int row);

 signals:
  void queryChanged();
  void choiceChanged();
  void currentChanged();
  void action(const QString& id);
  void command(int index);

 private:
  struct Item {
    QString section, name, icon, meta;
    int colour = -1;
    std::function<void()> run;
    // Shown while its row is the current one.
    QString theme = {};
  };
  void rebuild();
  void refresh();
  void gather(const std::function<void(Item)>& add);

  Workspace* workspace_;
  Settings* settings_;
  QString query_, choice_, shown_;
  QVariantList commands_;
  QList<Item> items_;
  int current_ = 0;
  int row_ = -1;
};
