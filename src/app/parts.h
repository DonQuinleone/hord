#pragma once

#include <memory>
#include <vector>

#include <QElapsedTimer>
#include <QPointer>
#include <QProcess>
#include <QQmlParserStatus>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "app/workspace.h"

// A command whose output is shown in the status bar. Its shell starts once and
// runs the command each time it is told which folder to run it in.
class PartCommand : public QObject {
  Q_OBJECT

 public:
  PartCommand(StatusPart part, QObject* parent);
  ~PartCommand() override;

  const StatusPart& part() const { return part_; }
  const QString& text() const { return text_; }
  void ask(const QString& folder);
  // How long until it should be asked again, in milliseconds.
  qint64 due() const;

 signals:
  void answered();

 private:
  void start();
  void send();
  void read();
  void setText(const QString& text);

  StatusPart part_;
  QPointer<QProcess> process_;
  QByteArray read_;
  QString text_, folder_;
  QElapsedTimer asked_;
  bool ready_ = false, waiting_ = false, wanted_ = false;
};

// What the parts of the status bar show for the terminal that is open.
class Parts : public QObject, public QQmlParserStatus {
  Q_OBJECT
  Q_INTERFACES(QQmlParserStatus)
  QML_ELEMENT
  Q_PROPERTY(Settings* settings MEMBER settings_ REQUIRED)
  Q_PROPERTY(Workspace* workspace MEMBER workspace_ REQUIRED)
  Q_PROPERTY(QStringList ids READ ids NOTIFY idsChanged)
  // One for each id: its text, its icon and how a screen reader says it.
  Q_PROPERTY(QVariantList values READ values NOTIFY valuesChanged)

 public:
  explicit Parts(QObject* parent = nullptr);

  QStringList ids() const { return ids_; }
  QVariantList values() const { return values_; }

  // The branch that a folder is on, or the start of the commit's own name when
  // it is on none.
  static QString branchOf(const QString& folder);

 signals:
  void idsChanged();
  void valuesChanged();

 private:
  void classBegin() override {}
  void componentComplete() override;
  void load();
  void follow();
  void refresh();
  void show();
  void lookForBranch(const QString& folder);

  Settings* settings_ = nullptr;
  Workspace* workspace_ = nullptr;
  QPointer<Session> session_;
  QList<StatusPart> parts_;
  std::vector<std::unique_ptr<PartCommand>> commands_;
  QStringList ids_;
  QVariantList values_;
  QString folder_, branch_;
  bool looking_ = false, lookAgain_ = false;
  QTimer settle_, tick_;
};
