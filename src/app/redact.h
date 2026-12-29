#pragma once

#include <functional>

#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

class QJsonDocument;
class QNetworkAccessManager;
class QNetworkReply;

struct Redacted {
  QString text;
  int hidden = 0;
};

// A "regex" hides the first of its groups that matched, or the whole match
// when it has none. A "glob" hides whole words, where * stands for any
// characters and ? for one.
struct RedactRule {
  QString name, kind, pattern;
  bool enabled = true;
  bool operator==(const RedactRule&) const = default;
};

QList<RedactRule> redactRules(const QJsonArray& array);
QJsonArray redactRulesJson(const QList<RedactRule>& rules);
// The rules Hord ships with.
const QList<RedactRule>& stockRules();

Redacted redact(const QString& text, const QList<RedactRule>& rules);
// Hides each of these wherever it occurs.
Redacted redact(const Redacted& redacted, const QStringList& secrets);

// Who looks for what the rules miss: Hord's own server when it has an address,
// otherwise Ollama's model by name, its smallest when that is empty, or none
// when it is "none".
struct RedactModel {
  QString ollama = "none";
  QUrl server = {};
  QByteArray key = {};
  bool asks() const { return server.isValid() || ollama != "none"; }
};

// Redacts with the rules at once, then asks a local model what they missed.
// done is called once, and never for a request that a newer one replaced.
class Redactor : public QObject {
  Q_OBJECT

 public:
  explicit Redactor(QObject* parent = nullptr);
  ~Redactor() override;

  static constexpr int kPatience = 3000;
  void redact(const QString& text, const QList<RedactRule>& rules, const RedactModel& model, std::function<void(const Redacted&)> done);
  // Whether the model will be asked about text this long.
  static bool asks(const QString& text);

 private:
  void ask(const QString& model);
  void ask(const RedactModel& model);
  // Hides what the model listed, in the JSON that content finds in its answer.
  void listen(const std::function<QString(const QJsonDocument&)>& content, const std::function<void()>& failed = {});
  void finish(const Redacted& redacted);

  QNetworkAccessManager* network_ = nullptr;
  QPointer<QNetworkReply> reply_;
  std::function<void(const Redacted&)> done_;
  Redacted pending_;
  QTimer deadline_;
  // The smallest model Ollama has, once it has said.
  QString found_;
};
