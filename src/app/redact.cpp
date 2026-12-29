#include "app/redact.h"

#include <algorithm>
#include <utility>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>

namespace {

using Spans = QList<std::pair<qsizetype, qsizetype>>;

// Small models are slow with more than this, and would not answer in time.
constexpr qsizetype kLongest = 8000;
constexpr qsizetype kShortestSecret = 4;
const QString kOllama = "http://localhost:11434";

Redacted mask(const QString& text, Spans spans) {
  std::sort(spans.begin(), spans.end());
  Spans merged;
  for (const auto& span : spans) {
    if (!merged.isEmpty() && span.first < merged.last().second) merged.last().second = std::max(merged.last().second, span.second);
    else merged.append(span);
  }
  Redacted result{text, 0};
  QString& out = result.text;
  out.clear();
  qsizetype at = 0;
  for (const auto& [start, end] : merged) {
    out += QStringView(text).sliced(at, start - at);
    bool fresh = false;
    for (qsizetype i = start; i < end; ++i) {
      const QChar c = text[i];
      if (c == '\n' || c == '\r') out += c;
      // One asterisk for a character outside the BMP, not one for each half.
      else if (!(c.isLowSurrogate() && i > start && text[i - 1].isHighSurrogate())) out += '*';
      fresh |= c != '*' && c != '\n' && c != '\r';
    }
    // What is already hidden is not counted again.
    result.hidden += fresh;
    at = end;
  }
  out += QStringView(text).sliced(at);
  return result;
}

bool trimmable(QChar c) { return QStringLiteral("\"'`()<>[]{},;:.!?").contains(c); }

const QJsonObject kFormat{
    {"type", "object"},
    {"properties", QJsonObject{{"secrets", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}}}}},
    {"required", QJsonArray{"secrets"}},
};

QString prompt(const QString& text) {
  return "List every secret in the terminal output below: passwords, API keys, access tokens, private keys, session cookies and other "
         "credentials. Copy each exactly as it appears, character for character. Asterisks are already hidden. Answer with "
         "{\"secrets\": []} if there are none.\n\n" +
         text;
}

}  // namespace

QList<RedactRule> redactRules(const QJsonArray& array) {
  QList<RedactRule> result;
  for (const auto& entry : array) {
    const auto rule = entry.toObject();
    result.append({rule["name"].toString(), rule["kind"].toString("regex"), rule["pattern"].toString(), rule["enabled"].toBool(true)});
  }
  return result;
}

QJsonArray redactRulesJson(const QList<RedactRule>& rules) {
  QJsonArray result;
  for (const auto& rule : rules) result.append(QJsonObject{{"name", rule.name}, {"kind", rule.kind}, {"pattern", rule.pattern}, {"enabled", rule.enabled}});
  return result;
}

const QList<RedactRule>& stockRules() {
  static const QList<RedactRule> rules = [] {
    QFile file(":/redaction.json");
    if (!file.open(QIODevice::ReadOnly)) return QList<RedactRule>();
    return redactRules(QJsonDocument::fromJson(file.readAll())["rules"].toArray());
  }();
  return rules;
}

Redacted redact(const QString& text, const QList<RedactRule>& rules) {
  QList<QRegularExpression> patterns, wild;
  for (const auto& rule : rules) {
    if (!rule.enabled || rule.pattern.trimmed().isEmpty()) continue;
    if (rule.kind == "glob") wild.append(QRegularExpression::fromWildcard(rule.pattern.trimmed(), Qt::CaseInsensitive, QRegularExpression::NonPathWildcardConversion));
    else if (QRegularExpression pattern(rule.pattern); pattern.isValid()) patterns.append(pattern);
  }
  Spans spans;
  for (const auto& pattern : patterns) {
    for (auto it = pattern.globalMatch(text); it.hasNext();) {
      const auto match = it.next();
      int group = 0;
      for (int i = 1; i <= match.lastCapturedIndex(); ++i) {
        if (match.capturedStart(i) >= 0) {
          group = i;
          break;
        }
      }
      if (match.capturedLength(group) > 0) spans.append({match.capturedStart(group), match.capturedEnd(group)});
    }
  }
  if (!wild.isEmpty()) {
    static const QRegularExpression word(R"(\S+)");
    for (auto it = word.globalMatch(text); it.hasNext();) {
      const auto match = it.next();
      qsizetype start = match.capturedStart(), end = match.capturedEnd();
      const auto matches = [&] {
        return std::any_of(wild.begin(), wild.end(), [&](const QRegularExpression& glob) { return glob.matchView(QStringView(text).sliced(start, end - start)).hasMatch(); });
      };
      if (!matches()) {
        // A word at the end of a sentence or in brackets is still that word.
        while (start < end && trimmable(text[start])) ++start;
        while (end > start && trimmable(text[end - 1])) --end;
        if (start == end || !matches()) continue;
      }
      spans.append({start, end});
    }
  }
  return mask(text, spans);
}

Redacted redact(const Redacted& redacted, const QStringList& secrets) {
  Spans spans;
  for (const auto& secret : secrets) {
    if (secret.size() < kShortestSecret || secret.contains('\n')) continue;
    for (qsizetype at = redacted.text.indexOf(secret); at >= 0; at = redacted.text.indexOf(secret, at + secret.size())) spans.append({at, at + secret.size()});
  }
  auto result = mask(redacted.text, spans);
  result.hidden += redacted.hidden;
  return result;
}

Redactor::Redactor(QObject* parent) : QObject(parent) {
  deadline_.setSingleShot(true);
  connect(&deadline_, &QTimer::timeout, this, [this] { finish(pending_); });
}

Redactor::~Redactor() {
  if (reply_) reply_->disconnect(this);
}

bool Redactor::asks(const QString& text) { return text.size() <= kLongest; }

void Redactor::redact(const QString& text, const QList<RedactRule>& rules, const RedactModel& model, std::function<void(const Redacted&)> done) {
  done_ = nullptr;
  finish({});
  pending_ = ::redact(text, rules);
  done_ = std::move(done);
  if (!asks(text) || !model.asks()) return finish(pending_);
  if (!network_) network_ = new QNetworkAccessManager(this);
  deadline_.start(kPatience);
  if (model.server.isValid()) return ask(model);
  if (!model.ollama.isEmpty()) return ask(model.ollama);
  if (!found_.isEmpty()) return ask(found_);

  reply_ = network_->get(QNetworkRequest(QUrl(kOllama + "/api/tags")));
  connect(reply_, &QNetworkReply::finished, this, [this, reply = reply_.data()] {
    reply->deleteLater();
    const auto models = QJsonDocument::fromJson(reply->readAll())["models"].toArray();
    qint64 least = 0;
    for (const auto& entry : models) {
      const auto model = entry.toObject();
      const auto name = model["name"].toString();
      const auto family = model["details"]["family"].toString();
      const auto size = model["size"].toInteger();
      // Models that only embed text cannot answer.
      if (name.contains("embed") || family.contains("bert")) continue;
      if (found_.isEmpty() || size < least) {
        found_ = name;
        least = size;
      }
    }
    if (found_.isEmpty()) return finish(pending_);
    ask(found_);
  });
}

void Redactor::ask(const QString& model) {
  const QJsonObject body{
      {"model", model},
      {"stream", false},
      {"format", kFormat},
      {"options", QJsonObject{{"temperature", 0}}},
      {"prompt", prompt(pending_.text)},
  };
  QNetworkRequest request(QUrl(kOllama + "/api/generate"));
  request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  reply_ = network_->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
  listen([](const QJsonDocument& answer) { return answer["response"].toString(); },
         [this, model] {
           // The model may have been removed since.
           if (model == found_) found_.clear();
         });
}

void Redactor::ask(const RedactModel& model) {
  const QJsonObject body{
      {"messages", QJsonArray{QJsonObject{{"role", "user"}, {"content", prompt(pending_.text)}}}},
      {"temperature", 0},
      {"response_format", QJsonObject{{"type", "json_schema"}, {"json_schema", QJsonObject{{"name", "secrets"}, {"schema", kFormat}}}}},
  };
  QNetworkRequest request(model.server.resolved(QUrl("/v1/chat/completions")));
  request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  if (!model.key.isEmpty()) request.setRawHeader("Authorization", "Bearer " + model.key);
  reply_ = network_->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
  listen([](const QJsonDocument& answer) { return answer["choices"][0]["message"]["content"].toString(); });
}

void Redactor::listen(const std::function<QString(const QJsonDocument&)>& content, const std::function<void()>& failed) {
  connect(reply_, &QNetworkReply::finished, this, [this, content, failed, reply = reply_.data()] {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
      if (failed) failed();
      return finish(pending_);
    }
    const auto answer = QJsonDocument::fromJson(content(QJsonDocument::fromJson(reply->readAll())).toUtf8());
    QStringList secrets;
    for (const auto& secret : answer["secrets"].toArray()) secrets.append(secret.toString());
    finish(::redact(pending_, secrets));
  });
}

void Redactor::finish(const Redacted& redacted) {
  deadline_.stop();
  if (reply_) {
    reply_->disconnect(this);
    reply_->abort();
    reply_->deleteLater();
    reply_ = nullptr;
  }
  if (auto done = std::exchange(done_, nullptr)) done(redacted);
}
