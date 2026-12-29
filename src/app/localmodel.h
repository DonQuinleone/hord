#pragma once

#include <QCryptographicHash>
#include <QFile>
#include <QObject>
#include <QPointer>

#include "app/redact.h"

class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class Settings;

// Downloads llama.cpp's server and a model for it, and runs the server while
// redaction asks that model.
class LocalModel : public QObject {
  Q_OBJECT

 public:
  struct Offer {
    QString id, name, url;
    qint64 size;
    QByteArray sha256;
    QString file() const;
  };

  explicit LocalModel(Settings* settings);
  ~LocalModel() override;

  static const QList<Offer>& offers();
  static const Offer* offer(const QString& id);
  // llama.cpp's server for this kind of computer.
  static const Offer& server();
  // Memory in bytes, and whether the server can use the graphics chip.
  static QString recommended(qint64 memory, bool accelerated);
  static QString recommended();
  static QString directory();

  bool downloaded(const QString& id) const;
  // The model Hord offers that is chosen, or none when Ollama is.
  QString chosen() const;
  QString downloading() const { return downloading_; }
  // From 0 to 100, while one downloads.
  int progress() const { return percent_; }
  void download(const QString& id);
  void cancel();
  void remove(const QString& id);
  // Starts the server if it should be running, and says what to ask.
  RedactModel model();

 signals:
  void changed();

 private:
  static QString serverPath();
  static QString modelPath(const Offer& offer);
  void fetchNext();
  void fetch(const Offer& what, const QString& path, std::function<void()> then);
  void fail(const QString& why);
  void halt();
  // Starts or stops the server to suit the settings.
  void update();
  void stop();

  Settings* settings_;
  QNetworkAccessManager* network_ = nullptr;
  QPointer<QNetworkReply> reply_;
  QPointer<QProcess> unpacking_;
  QFile part_;
  QCryptographicHash hash_{QCryptographicHash::Sha256};
  QString downloading_;
  qint64 received_ = 0, total_ = 0;
  int percent_ = 0;
  QPointer<QProcess> server_;
  QString serving_;
  // A model whose server stopped by itself, so is not started again.
  QString broken_;
  QUrl address_;
  QByteArray key_;
};
