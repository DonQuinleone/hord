#pragma once

#include <memory>
#include <vector>

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

#include "app/hosts.h"
#include "app/session.h"
#include "app/settings.h"

struct Tool {
  QString name;
  QString icon;
  QString command;
};

// The projects and their terminals, as the rows of the project list.
class Workspace : public QAbstractListModel {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("")
  Q_PROPERTY(Session* current READ current NOTIFY currentChanged)
  Q_PROPERTY(QString projectName READ projectName NOTIFY currentChanged)
  Q_PROPERTY(int projectColour READ projectColour NOTIFY currentChanged)

 public:
  enum Role { KindRole = Qt::UserRole, NameRole, ColourRole, IconRole, StateRole, CountRole, CurrentRole };

  struct Project {
    QString name;
    int colour = 0;
    QString folder;
    std::vector<std::unique_ptr<Session>> sessions;
  };

  Workspace(Settings* settings, QObject* parent = nullptr);
  ~Workspace() override;

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  const std::vector<Project>& projects() const { return projects_; }
  HostList& hosts() { return hosts_; }
  const QList<Tool>& tools() const { return tools_; }

  Session* current() const;
  QString projectName() const;
  int projectColour() const;

  Q_INVOKABLE void newShell();
  Q_INVOKABLE void newProject(const QString& name);
  Q_INVOKABLE void rename(const QString& name);
  Q_INVOKABLE void renameProject(const QString& name);
  Q_INVOKABLE void setProjectColour(int colour);
  Q_INVOKABLE void setProjectFolder(const QString& folder);
  Q_INVOKABLE QString projectFolder() const;
  Q_INVOKABLE void closeTerminal();
  Q_INVOKABLE void closeProject();
  Q_INVOKABLE void step(int by);
  Q_INVOKABLE void stepProject(int by);
  Q_INVOKABLE void selectRow(int row);
  Q_INVOKABLE void selectTerminal(int number);
  Q_INVOKABLE void refreshHosts();

  void openHost(const RemoteHost& host);
  void openTool(const Tool& tool);
  void select(size_t project, size_t session);

 signals:
  void currentChanged();
  void message(const QString& text);

 private:
  void load();
  void save() const;
  void add(Session::Spec spec);
  Session* adopt(Project& project, Session::Spec spec);
  void changeRows();
  void findTools();
  Project& project() { return projects_[project_]; }
  QString path() const { return Settings::directory() + "/projects.json"; }

  Settings* settings_;
  HostList hosts_;
  QList<Tool> tools_;
  std::vector<Project> projects_;
  size_t project_ = 0;
  size_t session_ = 0;
  bool readable_ = true;
};
