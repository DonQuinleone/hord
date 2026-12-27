#pragma once

#include <array>
#include <memory>
#include <vector>

#include <QAbstractListModel>
#include <QJsonObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "app/hosts.h"
#include "app/panes.h"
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
  Q_PROPERTY(int projectCount READ projectCount NOTIFY currentChanged)
  // Where each terminal in the window is, as parts of it, and the lines between.
  Q_PROPERTY(QVariantList panes READ panes NOTIFY currentChanged)
  Q_PROPERTY(QVariantList dividers READ dividers NOTIFY currentChanged)
  Q_PROPERTY(int pane READ pane NOTIFY currentChanged)
  // The row of the project list for what is open.
  Q_PROPERTY(int row READ row NOTIFY currentChanged)
  Q_PROPERTY(QStringList toolNames READ toolNames NOTIFY toolsChanged)

 public:
  enum Role { KindRole = Qt::UserRole, NameRole, ColourRole, IconRole, StateRole, CountRole, CurrentRole, NumberRole, CollapsedRole };

  struct Project {
    // Stays the same wherever the project goes.
    int key = nextKey_++;
    QString name;
    int colour = 0;
    QString folder;
    std::vector<std::unique_ptr<Session>> sessions;
    // The terminal that was open here last.
    size_t open = 0;
    bool collapsed = false;
    // The terminals that are shown together.
    std::vector<Panes> splits = {};
  };

  Workspace(Settings* settings, QObject* parent = nullptr);
  ~Workspace() override;

  int rowCount(const QModelIndex& parent = {}) const override;
  QVariant data(const QModelIndex& index, int role) const override;
  QHash<int, QByteArray> roleNames() const override;

  const std::vector<Project>& projects() const { return projects_; }
  HostList& hosts() { return hosts_; }
  // The tools in the settings, then the ones found on this computer.
  QList<Tool> tools() const { return ownTools() + found_; }
  QList<Tool> ownTools() const;
  QStringList toolNames() const;
  const QList<Tool>& foundTools() const { return found_; }
  const QStringList& hostStatus() const { return hosts_.status(); }
  // The groups and hosts that could be asked to mark commands, each as the
  // settings name it, a name to show and what it is.
  QList<std::array<QString, 3>> markable() const;
  Q_INVOKABLE void openToolAt(int index, int row = -1);
  Q_INVOKABLE void openPreferredTool();

  Session* current() const;
  QString projectName() const;
  int projectColour() const;
  int projectCount() const { return static_cast<int>(projects_.size()); }
  Q_INVOKABLE static QStringList colourNames();

  QVariantList panes() const;
  QVariantList dividers() const;
  int pane() const;
  int row() const { return rowOf(project_) + (shown(project()) ? 1 + int(project().open) : 0); }
  Q_INVOKABLE void selectPane(int pane);
  // Opens a new terminal beside the one in front, or below it.
  Q_INVOKABLE void split(bool below);
  Q_INVOKABLE void moveDivider(int divider, double share);
  Q_INVOKABLE void growPane(double by);
  // "left", "right", "up" or "down".
  Q_INVOKABLE void stepPane(const QString& side);
  Q_INVOKABLE void zoomPane();

  Q_INVOKABLE void newShell();
  // Puts the next new terminal in the project of this row.
  Q_INVOKABLE void aim(int row);
  Q_INVOKABLE void newProject(const QString& name);
  // These act on one row of the list, or on what is open when there is no row.
  Q_INVOKABLE void rename(const QString& name, int row = -1);
  Q_INVOKABLE void renameProject(const QString& name, int row = -1);
  Q_INVOKABLE void setProjectColour(int colour, int row = -1);
  Q_INVOKABLE void setProjectFolder(const QString& folder, int row = -1);
  Q_INVOKABLE QString terminalName(int row = -1) const;
  int projectAt(int row) const { return static_cast<int>(at(row).project); }
  Q_INVOKABLE QString nameOfProject(int row = -1) const;
  Q_INVOKABLE int colourOfProject(int row = -1) const;
  Q_INVOKABLE QString projectFolder(int row = -1) const;
  Q_INVOKABLE void toggleProject(int row = -1);
  Q_INVOKABLE void moveTerminalBy(int by, int row = -1);
  Q_INVOKABLE void moveTerminalTo(int project, int row = -1);
  Q_INVOKABLE void moveProjectBy(int by, int row = -1);
  // Drags one row to just before another. dropRow says where it would land, or
  // -1 if it would stay where it is.
  Q_INVOKABLE int dropRow(int from, int to) const;
  Q_INVOKABLE void dragRow(int from, int to);
  Q_INVOKABLE void closeTerminal(int row = -1);
  Q_INVOKABLE void closeProject(int row = -1);
  Q_INVOKABLE void step(int by);
  Q_INVOKABLE void stepProject(int by);
  Q_INVOKABLE void selectRow(int row);
  Q_INVOKABLE void selectTerminal(int number);
  Q_INVOKABLE void selectProject(int number);
  Q_INVOKABLE void refreshHosts();

  // Lets every terminal carry on after the window closes, whatever the setting.
  void leaveRunning();

  // Where the window was, and whether it was maximised or full screen.
  QJsonObject window() const { return window_; }
  void setWindow(const QJsonObject& window);
  // Makes the projects that are open now the ones to start with.
  void startWithTheseProjects();
  void openHost(const RemoteHost& host);
  void openTool(const Tool& tool);
  void select(size_t project, size_t session);

 signals:
  void currentChanged();
  // A new terminal has opened.
  void opened();
  void toolsChanged();
  void hostsChanged();
  void message(const QString& text);

 private:
  void load();
  void save() const;
  void saveHistory() const;
  void add(Session::Spec spec);
  // Tells every terminal whether it is in the window, and starts those that are.
  void show();
  Panes shownPanes() const;
  static Panes* splitWith(Project& project, const Session* session);
  // Returns the one that takes over its room.
  static Session* leaveSplit(Project& project, const Session* session);
  Session* adopt(Project& project, Session::Spec spec);
  // The same, ready for a new terminal in the project that is open.
  Session::Spec named(Session::Spec spec) const;
  void changeRows();
  // Adds, removes and moves rows until the list matches the projects.
  void syncRows();
  struct Place {
    size_t project = 0;
    size_t session = 0;
  };
  Place at(int row) const;
  int rowOf(size_t project) const;
  // The rows shown below a project's own.
  static int shown(const Project& project) { return project.collapsed ? 0 : static_cast<int>(project.sessions.size()); }
  Place landing(int from, int to) const;
  void moveTerminal(Place from, Place to);
  void moveProject(size_t from, size_t to);
  Session* sessionAt(Place place) const;
  void findTools();
  Project& project() { return projects_[project_]; }
  const Project& project() const { return projects_[project_]; }
  QString path() const { return Settings::directory() + "/projects.json"; }

  Settings* settings_;
  HostList hosts_;
  QList<Tool> found_;
  QList<HostSource> hostSources_;
  QJsonArray ownTools_;
  std::vector<Project> projects_;
  // The project list as it was last told to anyone who shows it.
  struct Row {
    int project;
    const Session* session;
    bool operator==(const Row&) const = default;
  };
  std::vector<Row> rows_;
  static inline int nextKey_ = 0;
  size_t project_ = 0;
  int target_ = -1;
  // Shows only the terminal in front, whatever it was split with.
  bool zoomed_ = false;
  bool readable_ = true;
  QJsonObject window_;
  QTimer save_;
};
