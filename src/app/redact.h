#pragma once

#include <functional>

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;

struct Redacted {
  QString text;
  int hidden = 0;
};

// Hides common secrets, and words that match any of the globs, with one
// asterisk per character.
Redacted redact(const QString& text, const QStringList& globs = {});
// Hides each of these wherever it occurs.
Redacted redact(const Redacted& redacted, const QStringList& secrets);

// Redacts with the patterns at once, then asks a local model what they missed.
// done is called once, and never for a request that a newer one replaced.
class Redactor : public QObject {
  Q_OBJECT

 public:
  explicit Redactor(QObject* parent = nullptr);
  ~Redactor() override;

  static constexpr int kPatience = 3000;
  void redact(const QString& text, const QStringList& globs, const QString& model, std::function<void(const Redacted&)> done);
  // Whether the model will be asked about text this long.
  static bool asks(const QString& text);

 private:
  void ask(const QString& model);
  void finish(const Redacted& redacted);

  QNetworkAccessManager* network_ = nullptr;
  QPointer<QNetworkReply> reply_;
  std::function<void(const Redacted&)> done_;
  Redacted pending_;
  QTimer deadline_;
  // The smallest model Ollama has, once it has said.
  QString found_;
};
