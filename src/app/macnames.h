#pragma once

#include <QTranslator>

// Qt calls the item that owns ⌘, "Preferences". macOS now calls it "Settings".
class MacNames : public QTranslator {
 public:
  using QTranslator::QTranslator;
  bool isEmpty() const override { return false; }
  QString translate(const char* context, const char* text, const char*, int) const override {
    return QLatin1String(context) == "MAC_APPLICATION_MENU" && QLatin1String(text).startsWith(QLatin1String("Preferences")) ? tr("Settings…") : QString();
  }
};
