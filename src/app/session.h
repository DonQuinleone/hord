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
    QStringList groups = {};  // what the host belongs to
  };

  static QString runDirectory();
  static QString scriptDirectory();
  // What terminals showed when Hord last closed.
  static QString historyDirectory();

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
  // Returns false if there is none.
  bool reconnect();
  // Shows the saved output above the program when it first starts.
  void restoreHistory() { restores_ = true; }
  void saveHistory() const;
  // Where its program is now, or where it would start.
  QString folder() const;
  void send(const QByteArray& input);
  // Types text as a paste does. Several lines would each run as they arrive
  // unless the program expects a paste. Unless the caller is sure, nothing is
  // typed then, and this returns false.
  bool paste(QByteArray text, bool sure = false);
  void report(const QByteArray& bytes);
  void resize(const hord::Size& size);
  void close();
  // Ends what was left running for it, if anything was, without showing it.
  void end();
  void leaveRunning();
  // Whether it is the one in front, and whether it is in the window at all.
  void setCurrent(bool current, bool shown);

 signals:
  void changed();
  void titleChanged();
  void updated();
  // A program starts, or has finished, a change that is to appear all at once.
  // Sent while its output is being read.
  void held(bool held);
  void replaced();
  void clipboard(const QString& text);

 private:
  QString socketPath() const;
  QString historyPath() const { return historyDirectory() + "/" + spec_.id; }
  QStringList arguments(QProcessEnvironment& environment) const;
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
  uint32_t program_ = 0;
  bool restores_ = false;
  bool launched_ = false;
  bool started_ = false;
  bool mayLaunch_ = false;
  bool sized_ = false;
  bool asking_ = false;
  bool waitingForSize_ = false;
  bool ended_ = false;
  bool closing_ = false;
  bool current_ = false;
  bool shown_ = false;
};
