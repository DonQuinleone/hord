#pragma once

#include <functional>

#include <QObject>
#include <QTimer>

// Puts secrets on the clipboard. Clipboard managers are asked not to keep them,
// and each is taken away again unless something else has been copied since.
class SecretClipboard : public QObject {
  Q_OBJECT

 public:
  explicit SecretClipboard(QObject* parent = nullptr);
  ~SecretClipboard() override { clear(); }

  void copy(const QString& text, int milliseconds);

 signals:
  void cleared();

 private:
  void clear();

  // Returns whether the secret was still there.
  std::function<bool()> clear_;
  QTimer timer_;
};
