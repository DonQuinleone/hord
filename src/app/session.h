#pragma once

#include <memory>

#include <QElapsedTimer>
#include <QLocalSocket>
#include <QTimer>
#include <QObject>
#include <QProcessEnvironment>
#include <QtQml/qqmlregistration.h>

#include "core/protocol.h"

class Settings;

// One terminal in the window, connected to the host process that owns it.
class Session : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("")
  Q_PROPERTY(QString name READ name NOTIFY changed)
  Q_PROPERTY(QString icon READ icon NOTIFY changed)
  Q_PROPERTY(QString state READ state NOTIFY changed)
  Q_PROPERTY(QString title READ title NOTIFY titleChanged)

 public:
  struct Spec {
    QString id;
    QString name;
    QString kind = "shell";  // "shell", "ssh" or "tool"
    QString icon = "shell";
    QString command;  // the SSH arguments, or the tool's command line
    QString folder;
  };

  static QString runDirectory();
  static QString scriptDirectory();

  Session(Spec spec, Settings* settings, QObject* parent);
  ~Session() override;

  const Spec& spec() const { return spec_; }
  QString id() const { return spec_.id; }
  QString name() const { return spec_.name; }
  void setName(const QString& name);
  QString icon() const { return spec_.icon; }
  QString state() const { return state_; }
  QString title() const;

  hord::Terminal* terminal() const { return terminal_.get(); }
  bool ended() const { return ended_; }

  void start();
  // Connects to a terminal that was left running, and starts nothing new.
  void reconnect();
  void send(const QByteArray& input);
  void report(const QByteArray& bytes);
  void resize(const hord::Size& size);
  void close();
  void leaveRunning();
  void setCurrent(bool current);

 signals:
  void changed();
  void titleChanged();
  void updated();
  void replaced();
  void clipboard(const QString& text);

 private:
  QString socketPath() const;
  QStringList program(QProcessEnvironment& environment) const;
  void begin();
  void attach();
  void launch();
  void write(hord::Frame type, std::string_view body);
  void receive();
  void handle(hord::Frame type, std::string_view body);
  void listen();
  void connected();
  void sendSettings();
  void askForSize();
  bool waiting() const;
  void lookAtProgress();
  void setState(const QString& state);
  void finish();

  Spec spec_;
  Settings* settings_;
  QLocalSocket socket_;
  QTimer retry_;
  hord::FrameReader reader_;
  std::unique_ptr<hord::Terminal> terminal_;
  hord::Size size_;
  hord::Size asked_;
  std::string colours_;
  QTimer look_;
  QString state_;
  QElapsedTimer busy_;
  int attempts_ = 0;
  bool launched_ = false;
  bool started_ = false;
  bool mayLaunch_ = false;
  bool sized_ = false;
  bool asking_ = false;
  bool waitingForSize_ = false;
  bool ended_ = false;
  bool closing_ = false;
  bool current_ = false;
};
