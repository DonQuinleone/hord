#include "app/redact.h"

#include <cstring>

#include <QRegularExpression>

#include "check.h"

namespace {

QList<RedactRule> withGlobs(const QStringList& globs) {
  auto rules = stockRules();
  for (const auto& glob : globs) rules.append({glob, "glob", glob});
  return rules;
}
std::string hidden(const QString& text, const QStringList& globs = {}) { return redact(text, withGlobs(globs)).text.toStdString(); }
// The whole of it is hidden.
void gone(const char* text) { EXPECT_EQ(hidden(text), std::string(strlen(text), '*')); }

}  // namespace

int main() {
  // Each kind on its own, keeping what says what it is.
  EXPECT_EQ(hidden("key AKIAIOSFODNN7EXAMPLE here"), "key ******************** here");
  EXPECT_EQ(hidden("aws_secret_access_key = wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY"), "aws_secret_access_key = ****************************************");
  gone("ghp_abcdefghijklmnopqrstuvwxyz0123456789");
  gone("github_pat_11ABCDEFG0123456789_abcdefghijklmnop");
  gone("glpat-abcdefghij0123456789");
  gone("xoxb-1234567890-abcdefghij");
  EXPECT_EQ(hidden("https://hooks.slack.com/services/T000/B000/XXXX"), "https://hooks.slack.com/services/**************");
  gone("sk_live_abcdefghijklmnop1234");
  EXPECT_EQ(hidden("OPENAI_API_KEY sk-proj-abcdefghijklmnopqrstuvwxyz"), "OPENAI_API_KEY " + std::string(34, '*'));
  gone("sk-ant-api03-abcdefghijklmnopqrstuvwxyz");
  gone("eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiIxMjM0NTY3ODkwIn0.dozjgNryP4J3jVmNHl0w5N_XgL0n3I9PlFUP0THsR8U");
  EXPECT_EQ(hidden("-----BEGIN OPENSSH PRIVATE KEY-----\nb3BlbnNzaC1r\nZXktdjEAAAA\n-----END OPENSSH PRIVATE KEY-----"),
            "-----BEGIN OPENSSH PRIVATE KEY-----\n************\n***********\n-----END OPENSSH PRIVATE KEY-----");
  EXPECT_EQ(hidden("git clone https://josh:hunter22@git.example.com/x.git"), "git clone https://josh:********@git.example.com/x.git");
  EXPECT_EQ(hidden("Authorization: Bearer abc.def.ghi"), "Authorization: Bearer ***********");
  EXPECT_EQ(hidden("curl -H 'X: y' --oauth2-bearer x Bearer abcdefghijklmnop1234"), "curl -H 'X: y' --oauth2-bearer x Bearer ********************");
  EXPECT_EQ(hidden("DB_PASSWORD=hunter22 next"), "DB_PASSWORD=******** next");
  EXPECT_EQ(hidden("\"client_secret\": \"s3cr3t value\","), "\"client_secret\": \"************\",");
  EXPECT_EQ(hidden("password: 'p@ss'"), "password: '****'");
  EXPECT_EQ(hidden("https://example.com/?token=abc123&page=2"), "https://example.com/?token=******&page=2");

  // A prompt that asks for a password hides nothing on the next line.
  EXPECT_EQ(hidden("Password:\nok"), "Password:\nok");
  // Code compares and assigns.
  EXPECT_EQ(hidden("token := next()\nif token == \"\" {"), "token := next()\nif token == \"\" {");

  // Ordinary output stays as it is.
  const QString log = "commit 3f2a9c1e8b7d6f5a4c3b2a1908f7e6d5c4b3a291\n"
                      "Author: Jo Bloggs <jo@example.com>\n"
                      "Date:   Tue Dec 29 10:00:00 2026 +0000\n\n"
                      "    Hide secrets in what is copied\n\n"
                      " src/app/redact.cpp | 120 +++++\n"
                      "/usr/local/bin/hord ~/Projects/hord/build sha256:9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08\n"
                      "-rw-r--r--  1 jo  staff  4096 Dec 29 10:00 settings.json\n"
                      "https://example.com/a/b?q=1 user@host:~/path\n";
  const auto plain = redact(log, stockRules());
  EXPECT_EQ(plain.text.toStdString(), log.toStdString());
  EXPECT_EQ(plain.hidden, 0);

  // Globs match whole words, with the punctuation around them left out.
  EXPECT_EQ(hidden("mail jo@example.com, or (ann@Example.com).", {"*@example.com"}), "mail **************, or (***************).");
  EXPECT_EQ(hidden("abc-123 abc-1234 xabc-1", {"abc-???"}), "******* abc-1234 xabc-1");
  EXPECT_EQ(hidden("/srv/data/secret.txt", {"/srv/*"}), "********************");

  // Several are counted once each, and the length is kept, newlines and all.
  const QString two = "AKIAIOSFODNN7EXAMPLE\nDB_PASSWORD=hunter22 ok 🔑";
  const auto both = redact(two, stockRules());
  EXPECT_EQ(both.hidden, 2);
  EXPECT_EQ(both.text.size(), two.size());
  EXPECT_EQ(hidden("password=🔑🔑"), "password=**");

  // What the model finds is hidden where it occurs, and nothing else.
  const auto more = redact(both, {"ok", "never there", "hunter22", "ok 🔑"});
  EXPECT_EQ(more.text.toStdString(), "********************\nDB_PASSWORD=******** ****");
  EXPECT_EQ(more.hidden, 3);

  // Every stock rule is a regular expression that works.
  EXPECT_EQ(stockRules().size(), 17);
  for (const auto& rule : stockRules()) {
    EXPECT_EQ(rule.kind.toStdString(), "regex");
    EXPECT_EQ(QRegularExpression(rule.pattern).isValid(), true);
  }

  // Rules of one's own, and ones turned off.
  QList<RedactRule> own = {{"Order numbers", "regex", R"(\bORD-(\d+))"}, {"Hosts", "glob", "*.internal", false}};
  EXPECT_EQ(redact("ORD-1234 db.internal", own).text.toStdString(), "ORD-**** db.internal");
  own[1].enabled = true;
  EXPECT_EQ(redact("ORD-1234 db.internal", own).text.toStdString(), "ORD-**** ***********");
  // A broken expression hides nothing rather than everything.
  EXPECT_EQ(redact("abc", {{"Broken", "regex", "(abc"}}).text.toStdString(), "abc");
  EXPECT_EQ(redactRules(redactRulesJson(own)) == own, true);
  return 0;
}
