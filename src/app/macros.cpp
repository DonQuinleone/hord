#include "app/macros.h"

#include <algorithm>

#include <QClipboard>
#include <QGuiApplication>

#include "app/switcher.h"

namespace {

// Long enough to unlock a password manager.
constexpr int kTimeout = 120000;
constexpr int kSecretTime = 45000;

}  // namespace

Macros::Macros(QObject* parent) : QObject(parent) {
  connect(&secret_, &SecretClipboard::cleared, this, [this] { emit message(tr("Clipboard cleared")); });
}

void Macros::run(const QString& name) {
  const auto all = settings_->macros();
  const auto macro = std::find_if(all.begin(), all.end(), [&](const Macro& m) { return m.name == name; });
  if (macro == all.end()) return emit message(tr("No macro called %1").arg(name));
  if (macro->then == "open") return workspace_->openTool({macro->name, "macro", macro->command});

  QPointer session = workspace_->current();
  if ((macro->then == "here" || macro->then == "type") && (!session || session->ended())) return emit message(tr("No terminal for %1").arg(name));
  if (macro->then == "here") return session->send(macro->command.toUtf8() + '\r');

  if (findChild<QProcess*>(name)) return;
  emit message(tr("Running %1").arg(name));
  runInShell(macro->command, session ? session->folder() : QString(), QProcessEnvironment::systemEnvironment(), kTimeout, this,
             [=, this, macro = *macro](const ShellResult& result) { finish(macro, session, result); })
      ->setObjectName(name);
}

void Macros::finish(const Macro& macro, Session* session, const ShellResult& result) {
  const bool secret = macro.then == "secret";
  if (result.stopped) return emit message(tr("%1 was stopped").arg(macro.name));
  if (result.status != 0) {
    // What a program says when it fails could give a secret away.
    return emit message(secret || result.complaint.isEmpty() ? tr("%1 failed with status %2").arg(macro.name).arg(result.status)
                                                             : macro.name + ": " + result.complaint);
  }
  auto text = QString::fromUtf8(result.output);
  while (text.endsWith('\n') || text.endsWith('\r')) text.chop(1);
  if (text.isEmpty()) return emit message(tr("%1 printed nothing").arg(macro.name));

  if (macro.then == "type") {
    if (!session || session->ended()) return emit message(tr("No terminal for %1").arg(macro.name));
    return emit message(session->paste(text.toUtf8()) ? QString() : tr("%1 printed several lines, so nothing was typed").arg(macro.name));
  }
  if (secret) {
    secret_.copy(text, kSecretTime);
    return emit message(tr("%1 copied for %2 seconds").arg(macro.name).arg(kSecretTime / 1000));
  }
  QGuiApplication::clipboard()->setText(text);
  emit message(macro.name + ": " + tr("%1 copied").arg(lineCount(int(text.count('\n')) + 1)));
}
