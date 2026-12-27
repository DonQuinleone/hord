#include "app/secret.h"

#include <utility>

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

#ifdef Q_OS_MACOS
std::function<bool()> copyToPasteboard(const QString& text);
#endif

SecretClipboard::SecretClipboard(QObject* parent) : QObject(parent) {
  timer_.setSingleShot(true);
  connect(&timer_, &QTimer::timeout, this, &SecretClipboard::clear);
}

void SecretClipboard::copy(const QString& text, int milliseconds) {
#ifdef Q_OS_MACOS
  if (QGuiApplication::platformName() == "cocoa") clear_ = copyToPasteboard(text);
  else
#endif
  {
    // KDE's clipboard started this, and other clipboard managers look for it.
    static const auto kHint = QStringLiteral("x-kde-passwordManagerHint");
    auto* data = new QMimeData;
    data->setText(text);
    data->setData(kHint, "secret");
    QGuiApplication::clipboard()->setMimeData(data);
    clear_ = [text] {
      const auto* now = QGuiApplication::clipboard()->mimeData();
      if (!now || !now->hasFormat(kHint) || now->text() != text) return false;
      QGuiApplication::clipboard()->clear();
      return true;
    };
  }
  timer_.start(milliseconds);
}

void SecretClipboard::clear() {
  timer_.stop();
  if (const auto clear = std::exchange(clear_, {}); clear && clear()) emit cleared();
}
