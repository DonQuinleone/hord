#include "app/redact.h"

#include <algorithm>
#include <utility>

#include <QJsonArray>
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

const QList<QRegularExpression>& patterns() {
  // Where a pattern has groups, only the first that matched is hidden.
  static const QList<QRegularExpression> list = [] {
    QList<QRegularExpression> result;
    for (const char* pattern : {
             R"(-----BEGIN[A-Z ]* PRIVATE KEY-----\r?\n([\s\S]*?)(?:\r?\n-----END[A-Z ]* PRIVATE KEY-----|$))",
             R"(\b(?:AKIA|ASIA|ABIA|ACCA)[A-Z0-9]{16}\b)",
             R"(\bgh[pousr]_[A-Za-z0-9]{36,}\b)",
             R"(\bgithub_pat_[A-Za-z0-9_]{22,})",
             R"(\bgl(?:pat|ptt|dt|rt|cbt|soat|ft|imt)-[A-Za-z0-9_-]{20,})",
             R"(\bxox[abposr]-[A-Za-z0-9-]{10,})",
             R"(hooks\.slack\.com/services/([A-Za-z0-9/]+))",
             R"(\b(?:sk|rk)_(?:live|test)_[A-Za-z0-9]{16,})",
             R"(\bwhsec_[A-Za-z0-9]{24,})",
             R"(\bsk-[A-Za-z0-9_-]{20,})",
             R"(\bAIza[A-Za-z0-9_-]{35})",
             R"(\bnpm_[A-Za-z0-9]{36})",
             R"(\beyJ[A-Za-z0-9_-]{8,}\.eyJ[A-Za-z0-9_-]{8,}\.[A-Za-z0-9_-]*)",
             R"(\b[A-Za-z][A-Za-z0-9+.-]*://[^\s:/@]+:([^\s/@]+)@)",
             R"((?i)\b(?:proxy-)?authorization[ \t]*:[ \t]*(?:(?:bearer|basic|token|digest|negotiate)[ \t]+)?([^\s"']+))",
             R"(\bBearer[ \t]+([A-Za-z0-9._~+/=-]{16,}))",
             // Not := or ==, which are code.
             R"re((?i)[A-Za-z0-9_.-]*(?:password|passwd|secret|token|api[_-]?key|access[_-]?key|private[_-]?key)[A-Za-z0-9_.-]*["']?[ \t]*(?:=(?!=)|:(?![=:]))[ \t]*(?:"([^"\n]+)"|'([^'\n]+)'|([^\s"',;&]+)))re",
         }) {
      result.append(QRegularExpression(pattern));
    }
    return result;
  }();
  return list;
}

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

}  // namespace

Redacted redact(const QString& text, const QStringList& globs) {
  Spans spans;
  for (const auto& pattern : patterns()) {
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
  QList<QRegularExpression> wild;
  for (const auto& glob : globs) {
    if (!glob.trimmed().isEmpty()) wild.append(QRegularExpression::fromWildcard(glob.trimmed(), Qt::CaseInsensitive, QRegularExpression::NonPathWildcardConversion));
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

void Redactor::redact(const QString& text, const QStringList& globs, const QString& model, std::function<void(const Redacted&)> done) {
  done_ = nullptr;
  finish({});
  pending_ = ::redact(text, globs);
  done_ = std::move(done);
  if (!asks(text) || model == "none") return finish(pending_);
  if (!network_) network_ = new QNetworkAccessManager(this);
  deadline_.start(kPatience);
  if (!model.isEmpty()) return ask(model);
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
  static const QJsonObject format{
      {"type", "object"},
      {"properties", QJsonObject{{"secrets", QJsonObject{{"type", "array"}, {"items", QJsonObject{{"type", "string"}}}}}}},
      {"required", QJsonArray{"secrets"}},
  };
  const QJsonObject body{
      {"model", model},
      {"stream", false},
      {"format", format},
      {"options", QJsonObject{{"temperature", 0}}},
      {"prompt", "List every secret in the terminal output below: passwords, API keys, access tokens, private keys, session cookies and other "
                 "credentials. Copy each exactly as it appears, character for character. Asterisks are already hidden. Answer with "
                 "{\"secrets\": []} if there are none.\n\n" +
                     pending_.text},
  };
  QNetworkRequest request(QUrl(kOllama + "/api/generate"));
  request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
  reply_ = network_->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
  connect(reply_, &QNetworkReply::finished, this, [this, model, reply = reply_.data()] {
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
      // The model may have been removed since.
      if (model == found_) found_.clear();
      return finish(pending_);
    }
    const auto answer = QJsonDocument::fromJson(QJsonDocument::fromJson(reply->readAll())["response"].toString().toUtf8());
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
