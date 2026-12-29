#pragma once

#include <algorithm>

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QQuickTextDocument>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "app/hosts.h"
#include "app/keymap.h"
#include "app/redact.h"
#include "app/theme.h"

class LocalModel;

// One part of the status bar. "space" pushes what follows it to the right, and
// "command" shows the first line that a command prints.
struct StatusPart {
  QString id;
  QString name = {};
  QString command = {};
  // How often the command runs, in seconds.
  int every = 30;
  QString label() const;
  bool operator==(const StatusPart&) const = default;
};

// A command, and what becomes of what it prints: "copy", "secret" or "type".
// "here" runs it in the terminal that is open, and "open" in a new one.
struct Macro {
  QString name;
  QString command;
  QString then;
};

class Settings : public QObject {
  Q_OBJECT
  QML_ELEMENT
  QML_UNCREATABLE("")
  Q_PROPERTY(QString font READ font WRITE setFont NOTIFY changed)
  Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY changed)
  Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)
  Q_PROPERTY(QString darkTheme READ darkTheme NOTIFY changed)
  Q_PROPERTY(QString lightTheme READ lightTheme NOTIFY changed)
  Q_PROPERTY(QString keymap READ keymapName WRITE setKeymapName NOTIFY changed)
  Q_PROPERTY(bool keepRunning READ keepRunning WRITE setKeepRunning NOTIFY changed)
  Q_PROPERTY(bool markCommands READ markCommands WRITE setMarkCommands NOTIFY changed)
  Q_PROPERTY(bool showProjects READ showProjects WRITE setShowProjects NOTIFY changed)
  Q_PROPERTY(bool showStatusBar READ showStatusBar WRITE setShowStatusBar NOTIFY changed)
  Q_PROPERTY(bool showMenuBar READ showMenuBar WRITE setShowMenuBar NOTIFY changed)
  Q_PROPERTY(bool compactProjects READ compactProjects WRITE setCompactProjects NOTIFY changed)
  Q_PROPERTY(qreal projectWidth READ projectWidth WRITE setProjectWidth NOTIFY changed)
  Q_PROPERTY(int motion READ motion NOTIFY changed)
  Q_PROPERTY(bool newestFirst READ newestFirst WRITE setNewestFirst NOTIFY changed)
  Q_PROPERTY(QString optionAsAlt READ optionAsAlt WRITE setOptionAsAlt NOTIFY changed)
  Q_PROPERTY(QVariantList shortcuts READ shortcuts NOTIFY keysChanged)
  Q_PROPERTY(QStringList macroNames READ macroNames NOTIFY keysChanged)
  Q_PROPERTY(QString version READ version CONSTANT)
  Q_PROPERTY(QStringList credits READ credits CONSTANT)
  Q_PROPERTY(QVariantMap colours READ colours NOTIFY changed)
  Q_PROPERTY(QVariantList projectColours READ projectColours NOTIFY changed)
  // The colours of the window's own backgrounds, as clear as it should be.
  Q_PROPERTY(QVariantMap glass READ glass NOTIFY changed)

 public:
  explicit Settings(QObject* parent = nullptr);
  ~Settings() override;

  static QString directory();
  static QString version() { return HORD_VERSION; }
  static QStringList credits();
  // The guide in docs, without its pictures.
  static QString guide();
  Q_INVOKABLE static void spaceOut(QQuickTextDocument* document, qreal unit);
  Q_INVOKABLE QString path() const { return directory() + "/settings.json"; }

  QString font() const;
  void setFont(const QString& family) { set("font", family); }
  static QStringList fonts();
  static constexpr qreal kSmallestText = 6, kLargestText = 200;
  qreal fontSize() const;
  void setFontSize(qreal size);
  QString theme() const { return value("theme", "system").toString(); }
  void setTheme(const QString& theme) { set("theme", theme); }
  // The themes for a dark and a light window. "theme" says which is in use.
  QString darkTheme() const { return value("darkTheme", Theme::all()[0].name).toString(); }
  QString lightTheme() const { return value("lightTheme", Theme::all()[1].name).toString(); }
  void setThemeFor(bool dark, const QString& name) { set(dark ? "darkTheme" : "lightTheme", name); }
  // Uses a theme from now on, going dark or light to suit it.
  void chooseTheme(const QString& name);
  // Shows a theme without choosing it. An empty name ends that.
  void previewTheme(const QString& name);
  // How much of what is behind the window shows through, in per cent.
  static constexpr int kClearest = 90;
  int transparency() const { return std::clamp(int(value("transparency", 0.0).toDouble()), 0, kClearest); }
  void setTransparency(int percent) { set("transparency", std::clamp(percent, 0, kClearest)); }
  bool blur() const { return value("blur", true).toBool(); }
  void setBlur(bool blur) { set("blur", blur); }
  // "block", "bar", "underline" or "outline", until a program asks for another.
  QString cursor() const { return value("cursor", "block").toString(); }
  void setCursor(const QString& shape) { set("cursor", shape); }
  GhosttyCursorStyle cursorStyle() const;
  // "program" when a program asks for it, "on" or "off".
  QString cursorBlink() const { return value("cursorBlink", "program").toString(); }
  void setCursorBlink(const QString& when) { set("cursorBlink", when); }
  // "blink", "fade", "pulse" or "glow", whenever the cursor is animated.
  QString cursorAnimation() const { return value("cursorAnimation", "blink").toString(); }
  void setCursorAnimation(const QString& animation) { set("cursorAnimation", animation); }
  // "off", "smear", "comet", "sparks", "echo" or "ripple".
  QString cursorTrail() const;
  void setCursorTrail(const QString& style) { set("cursorTrail", style); }
  // "short" or "long".
  QString cursorTrailLength() const;
  void setCursorTrailLength(const QString& length) { set("cursorTrailLength", length); }
  // "theme", one of the project colours by name, or a colour such as "#ff8800".
  QString cursorColour() const { return value("cursorColour", "theme").toString(); }
  void setCursorColour(const QString& colour) { set("cursorColour", colour); }
  static const QStringList& projectColourIds();
  QString keymapName() const;
  void setKeymapName(const QString& name) { set("keymap", name); }
  // Only terminals that come back when Hord opens are worth keeping.
  bool keepRunning() const { return opens() == "terminals" && value("keepRunning", false).toBool(); }
  void setKeepRunning(bool keep) { set("keepRunning", keep); }
  // "home", "projects" or "terminals".
  QString opens() const;
  void setOpens(const QString& what) { set("opens", what); }
  // "last", "maximised" or "full-screen".
  QString window() const { return value("window", "last").toString(); }
  void setWindow(const QString& state) { set("window", state); }
  // "press", "double" or "hold".
  QString closeTerminal() const { return closing("closeTerminal", "holdToClose"); }
  void setCloseTerminal(const QString& way) { set("closeTerminal", way); }
  QString closeHord() const { return closing("closeHord", "holdToQuit"); }
  void setCloseHord(const QString& way) { set("closeHord", way); }
  bool markCommands() const { return value("markCommands", true).toBool(); }
  void setMarkCommands(bool mark) { set("markCommands", mark); }
  // The hosts whose shells are asked to mark commands too: what follows "ssh",
  // or the name of a group or source.
  QStringList markedHosts() const;
  void setHostMarked(const QString& host, bool marked);
  bool marks(const QString& host, const QStringList& groups) const;
  bool showProjects() const { return value("showProjects", true).toBool(); }
  void setShowProjects(bool show) { set("showProjects", show); }
  bool showStatusBar() const { return value("showStatusBar", true).toBool(); }
  void setShowStatusBar(bool show) { set("showStatusBar", show); }
  bool showMenuBar() const { return value("showMenuBar", true).toBool(); }
  void setShowMenuBar(bool show) { set("showMenuBar", show); }
  bool compactProjects() const { return value("compactProjects", false).toBool(); }
  void setCompactProjects(bool compact) { set("compactProjects", compact); }
  // In multiples of the label size. A width too small for names is compact.
  static constexpr qreal kNarrowestList = 8, kWidestList = 40;
  qreal projectWidth() const;
  void setProjectWidth(qreal width);
  Q_INVOKABLE void resetProjectWidth();
  Q_INVOKABLE void stepProjectWidth(int by);
  bool animations() const { return value("animations", true).toBool(); }
  void setAnimations(bool on) { set("animations", on); }
  // How long a small movement takes, in ms. None if the user wants none, here
  // or for the whole computer.
  int motion() const;
  bool newestFirst() const { return value("newestFirst", false).toBool(); }
  void setNewestFirst(bool on) { set("newestFirst", on); }
  QString optionAsAlt() const { return value("optionAsAlt", "none").toString(); }
  void setOptionAsAlt(const QString& side) { set("optionAsAlt", side); }
  bool redact() const { return value("redact", false).toBool(); }
  void setRedact(bool on);
  // "patterns" or "model", which also asks a local model what they missed.
  QString redactWith() const;
  void setRedactWith(const QString& with) { set("redactWith", with); }
  // One of the models Hord offers, "ollama" for Ollama's smallest, or the name
  // of one of Ollama's. None is the one recommended for this computer, or
  // Ollama's smallest until that is downloaded.
  QString redactModel() const { return value("redactModel", "").toString(); }
  void setRedactModel(const QString& name) { set("redactModel", name); }
  QString rulesPath() const { return directory() + "/redaction.json"; }
  const QList<RedactRule>& redactRules() const { return rules_; }
  // Writes the stock rules to the file of rules if there is none yet.
  void keepRedactRules();
  // These return what is wrong, or nothing.
  QString addRedactRule(const RedactRule& rule);
  QString changeRedactRule(int index, const RedactRule& rule);
  QString removeRedactRule(int index);
  // Puts the stock rules back as they were shipped, keeping the user's own.
  QString restoreRedactRules();
  LocalModel* localModel() const { return localModel_; }
  QList<HostSource> hostSources() const;
  QList<StatusPart> statusParts() const;
  QList<Macro> macros() const;
  QStringList macroNames() const;
  QJsonArray tools() const;
  // The AI tool to open first.
  QString tool() const { return value("tool", "").toString(); }
  void setTool(const QString& name) { set("tool", name); }

  // These return what is wrong, or nothing.
  QString addHostSource(const HostSource& source);
  void removeHostSource(int index);
  QString addStatusPart(const StatusPart& part);
  void moveStatusPart(int from, int to);
  void removeStatusPart(int index);
  QString addMacro(const Macro& macro);
  void removeMacro(int index);
  Q_INVOKABLE QString addTool(const QString& name, const QString& command);
  Q_INVOKABLE void removeTool(int index);

  // Every action with its label and its shortcuts in both modes.
  QVariantList shortcuts() const;
  Q_INVOKABLE QString menuShortcut(const QString& action) const { return keymap_.menuShortcut(action); }
  Q_INVOKABLE static QString label(const QString& action);
  // Gives an action a new shortcut and returns the label of the action that
  // had it before. A combination that types text is refused with "refused".
  Q_INVOKABLE QString setShortcut(const QString& action, int key, int modifiers);
  Q_INVOKABLE void removeShortcut(const QString& action);
  Q_INVOKABLE void resetShortcut(const QString& action);

  bool dark() const;
  const Theme& colourTheme() const;
  QVariantMap colours() const { return colourTheme().window; }
  QVariantList projectColours() const { return colourTheme().projects; }
  QVariantMap glass() const;
  // The colours of the dark or the light theme, whichever is in use.
  Q_INVOKABLE QVariantMap look(bool dark) const;
  hord::Colours terminalColours() const;

  Keymap& keymap() { return keymap_; }
  const Keymap& keymap() const { return keymap_; }

 public slots:
  void load();
  void resetFontSize();

 signals:
  void changed();
  void keysChanged();
  void problem(const QString& text);

 private:
  QJsonValue value(const QString& key, const QJsonValue& fallback) const;
  void set(const QString& key, const QJsonValue& value);
  void forget(const QString& key);
  void loadRules();
  QString saveRules(const QList<RedactRule>& rules);
  QString problemWith(const RedactRule& rule) const;
  QString closing(const QString& key, const QString& before) const;
  void setHostSources(const QList<HostSource>& sources);
  void setMacros(const QList<Macro>& macros);
  void setStatusParts(const QList<StatusPart>& parts);
  void loadKeys();
  void save();
  void setKeys(const QString& action, const QList<int>& sequence);

  QJsonObject values_;
  QString preview_;
  // Changes that have yet to be saved.
  QJsonObject pending_;
  QStringList forgotten_;
  QList<RedactRule> rules_;
  bool rulesReadable_ = true;
  LocalModel* localModel_ = nullptr;
  bool readable_ = true;
  QTimer save_;
  Keymap keymap_;
};
