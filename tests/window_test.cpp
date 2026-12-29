#include <QAbstractItemModelTester>
#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QTest>

#include <functional>

#include <unistd.h>

#include "app/cursortrail.h"
#include "app/hosts.h"
#include "app/logos.h"
#include "app/keymap.h"
#include "app/localmodel.h"
#include "app/parts.h"
#include "app/preferences.h"
#include "app/secret.h"
#include "app/settings.h"
#include "app/switcher.h"
#include "app/terminalview.h"
#include "app/window.h"
#include "app/workspace.h"
#include "core/png.h"

#ifdef Q_OS_MACOS
constexpr auto kMod = Qt::ControlModifier;
constexpr auto kModShift = Qt::ControlModifier | Qt::ShiftModifier;
constexpr auto kCtrl = Qt::MetaModifier;
constexpr auto kSuper = Qt::ControlModifier;
constexpr auto kSplit = Qt::ControlModifier | Qt::MetaModifier;
constexpr auto kNumber = Qt::ControlModifier;
#else
constexpr auto kMod = Qt::ControlModifier | Qt::ShiftModifier;
constexpr auto kModShift = Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier;
constexpr auto kCtrl = Qt::ControlModifier;
constexpr auto kSuper = Qt::MetaModifier;
constexpr auto kSplit = Qt::ControlModifier | Qt::AltModifier;
constexpr auto kNumber = Qt::AltModifier;
#endif

namespace {

void writeFile(const QString& path, const QByteArray& text, bool program = false) {
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly));
  file.write(text);
  if (program) file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

const QString kSystemPath = qEnvironmentVariable("PATH");

// The whole app, as main() puts it together.
struct App {
  explicit App(bool animated = false) {
    settings.setAnimations(animated);
    QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError>& list) { warnings += list.size(); });
    owned = openWindow(engine, settings, workspace, switcher);
    window = owned.get();
    if (!window) return;
    window->resize(1200, 760);
    view = pane();
    window->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(window));
  }
  void key(Qt::Key key, Qt::KeyboardModifiers modifiers = {}) { QTest::keyClick(window, key, modifiers); }
  void type(const QString& text) {
    for (const QChar c : text) QTest::keyClick(window, c.toLatin1());
  }
  // The view of the terminal that the keyboard goes to.
  TerminalView* pane() const { return window->property("terminal").value<TerminalView*>(); }
  hord::Terminal* terminal() const { return workspace.current() ? workspace.current()->terminal() : nullptr; }
  bool atPrompt() const { return terminal() && !terminal()->busy() && cursor() == 5; }
  int cursor() const {
    uint16_t x = 0;
    ghostty_terminal_get(terminal()->handle(), GHOSTTY_TERMINAL_DATA_CURSOR_X, &x);
    return x;
  }
  void run(const QString& command) {
    const auto before = terminal()->commandCount();
    type(command);
    key(Qt::Key_Return);
    QTRY_VERIFY(terminal()->commandCount() == before + 1 && atPrompt());
  }
  void find(const QString& text) {
    key(Qt::Key_K, kMod);
    type(text);
  }
  QString message() const { return window->findChild<QObject*>("status")->property("message").toString(); }
  void shot(const QString& name) {
    const auto directory = qEnvironmentVariable("HORD_SHOTS");
    if (!directory.isEmpty()) window->grabWindow().save(directory + "/" + name + ".png");
  }

  static inline qsizetype warnings = 0;
  Settings settings;
  Workspace workspace{&settings};
  // Fails the test if the project list is ever told something untrue.
  QAbstractItemModelTester honest{&workspace, QAbstractItemModelTester::FailureReportingMode::QtTest};
  Switcher switcher{&workspace, &settings};
  QQmlEngine engine;
  std::unique_ptr<QQuickWindow> owned;
  QQuickWindow* window = nullptr;
  TerminalView* view = nullptr;
};

// Takes the place of the browser.
class Browser : public QObject {
  Q_OBJECT

 public:
  Browser() { QDesktopServices::setUrlHandler("https", this, "open"); }
  ~Browser() override { QDesktopServices::unsetUrlHandler("https"); }
  QStringList opened;

 public slots:
  void open(const QUrl& address) { opened.append(address.toString()); }
};

}  // namespace

class WindowTest : public QObject {
  Q_OBJECT

  QTemporaryDir home_;

 private slots:
  void cleanup() { QCOMPARE(App::warnings, 0); }
  void init() {
    QVERIFY(home_.isValid());
    QDir(home_.path()).removeRecursively();
    QDir().mkpath(home_.path() + "/bin");
    qputenv("HORD_HOME", home_.path().toUtf8());
    qputenv("HOME", home_.path().toUtf8());
    const auto bin = home_.path() + "/bin";
    qputenv("PATH", bin.toUtf8() + ":/usr/bin:/bin");
    writeFile(bin + "/shell", "#!/bin/sh\nif [ \"$2\" = -i ]; then exec /bin/sh -c \"$4\"; fi\nPS1='far> ' exec /bin/sh\n", true);
    writeFile(bin + "/ssh", "#!/bin/sh\necho \"connected with $*\"\nPS1='far> ' exec /bin/sh\n", true);
    writeFile(bin + "/claude", "#!/bin/sh\nprintf 'Working\\r\\n'; read -r line; sleep 0.3; printf '\\a> '; read -r line\n", true);
    qputenv("SHELL", (bin + "/shell").toUtf8());
    // Where /bin/sh is bash, readline brackets pastes, so none would need asking about.
    qunsetenv("INPUTRC");
    writeFile(home_.path() + "/.inputrc", "set enable-bracketed-paste off\n");
    writeFile(bin + "/ansible-inventory",
              R"json(#!/bin/sh
echo $$ > "$HOME/pid"
while [ -e "$HOME/wait" ]; do sleep 0.02; done
echo '{"_meta": {"hostvars": {}}, "webservers": {"hosts": ["web2.example.com", "web3.example.com"]}}'
)json", true);
    writeFile(home_.path() + "/settings.json", R"({"theme": "dark", "font": "DejaVu Sans Mono", "fontSize": 28, "showProjects": true, "ansible": ["~"],
        "opens": "terminals", "holdToQuit": false, "holdToClose": false})");
  }

  void showsWholePicturesOnly() {
    const auto bin = home_.path() + "/bin/";
    const auto picture = [](const QByteArray& colour) {
      return "\033[?2026h\033[H\033[48;2;" + colour + "m" + QByteArray("\033[K\n").repeated(12) + "\033[m\033[?2026l";
    };
    writeFile(bin + "pictures", (picture("255;0;0") + picture("0;255;0")).repeated(500));
    writeFile(bin + "flood", "#!/bin/sh\nwhile [ -e " + bin.toUtf8() + "going ]; do cat " + bin.toUtf8() + "pictures; done\nprintf '\\n'\n", true);
    writeFile(bin + "half", "#!/bin/sh\nprintf '\\033[?2026h\\033[H\\033[48;2;0;0;255m\\033[K\\n'\nread -r line\nprintf '\\033[H\\033[K\\033[m\\033[?2026l'\nread -r line\n", true);
    App app;
    QTRY_VERIFY(app.atPrompt());
    const auto colours = [&] {
      const auto image = app.window->grabWindow();
      const qreal ratio = image.devicePixelRatio();
      const auto top = app.view->mapToScene({app.view->width() - 40, 0});
      QSet<QRgb> found;
      // Well inside the lines that every picture covers.
      for (int y = 20; y < 160; y += 4) found.insert(image.pixel((QPointF(top.x(), top.y() + y) * ratio).toPoint()));
      return found;
    };
    const auto before = colours();
    app.type("half");
    app.key(Qt::Key_Return);
    QTRY_VERIFY(app.terminal()->busy());
    QTest::qWait(300);
    QCOMPARE(colours(), before);
    app.key(Qt::Key_Return);
    QTRY_VERIFY(colours().contains(qRgb(0, 0, 255)));
    app.key(Qt::Key_Return);
    QTRY_VERIFY(!app.terminal()->busy());

    for (const bool newestFirst : {false, true}) {
      app.settings.setNewestFirst(newestFirst);
      app.type("clear");
      app.key(Qt::Key_Return);
      QTRY_VERIFY(app.atPrompt() && app.terminal()->commandCount() == 0);
      writeFile(bin + "going", {});
      app.type("flood");
      app.key(Qt::Key_Return);
      QTRY_VERIFY(colours() == QSet{qRgb(255, 0, 0)} || colours() == QSet{qRgb(0, 255, 0)});
      int torn = 0;
      for (int i = 0; i < 40; ++i) {
        QTest::qWait(10);
        torn += colours().size() > 1;
      }
      QCOMPARE(torn, 0);
      QFile::remove(bin + "going");
      QTRY_VERIFY(!app.terminal()->busy());
    }
  }

  void findsText() {
    writeFile(home_.path() + "/bin/words", "#!/bin/sh\necho 'Needle at the start'\nseq 200\necho 'a needle, another NEEDLE'\n", true);
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.run("words");
    auto* bar = app.view->findChild<QQuickItem*>("findBar");
    auto* count = app.view->findChild<QQuickItem*>("count");
    const auto shows = [&](const QString& text) { return count->property("text").toString() == text; };
    QVERIFY(!bar->isVisible());
    app.key(Qt::Key_F, kMod);
    QVERIFY(bar->isVisible());
    QVERIFY(app.view->findChild<QQuickItem*>("find")->hasActiveFocus());

    // The keys go to the bar, and none of them to the shell.
    app.type("needle");
    app.key(Qt::Key_Left, kCtrl);
    QTest::qWait(200);
    QCOMPARE(app.cursor(), 5);
    QCOMPARE(app.view->property("matchCount").toInt(), 3);
    QVERIFY(shows("3 of 3"));
    QVERIFY(!app.view->scrolledBack());

    // Away from the prompt, into the history, and round again.
    app.key(Qt::Key_Return);
    QVERIFY(shows("2 of 3"));
    QVERIFY(!app.view->scrolledBack());
    app.key(Qt::Key_Return);
    QVERIFY(shows("1 of 3"));
    QVERIFY(app.view->scrolledBack());
    app.key(Qt::Key_Return);
    QVERIFY(shows("3 of 3"));
    QVERIFY(!app.view->scrolledBack());
    app.key(Qt::Key_Return, Qt::ShiftModifier);
    QVERIFY(shows("1 of 3"));
    app.key(Qt::Key_Down);
    QVERIFY(shows("2 of 3"));

    auto* matchCase = app.view->findChild<QQuickItem*>("case");
    QTest::mouseClick(app.window, Qt::LeftButton, {}, matchCase->mapToScene(matchCase->boundingRect().center()).toPoint());
    QCOMPARE(app.view->property("matchCount").toInt(), 1);
    QVERIFY(shows("1 of 1"));
    app.type("s");
    QVERIFY(shows("None"));
    QTest::mouseClick(app.window, Qt::LeftButton, {}, matchCase->mapToScene(matchCase->boundingRect().center()).toPoint());
    app.key(Qt::Key_Backspace);
    QCOMPARE(app.view->property("matchCount").toInt(), 3);

    // New output is looked through too.
    app.workspace.current()->send("echo needle\r");
    QTRY_COMPARE(app.view->property("matchCount").toInt(), 5);
    app.shot("find");

    app.key(Qt::Key_Escape);
    QVERIFY(!bar->isVisible());
    QVERIFY(app.view->hasActiveFocus());
    QCOMPARE(app.view->property("matchCount").toInt(), 0);
    app.run("true");

    // It opens again with what it had, all of it chosen to be typed over.
    app.key(Qt::Key_F, kMod);
    QCOMPARE(app.view->property("matchCount").toInt(), 5);
    app.type("start");
    QVERIFY(shows("1 of 1"));
    QVERIFY(app.view->scrolledBack());
    app.key(Qt::Key_Escape);
  }

  void opensLinks() {
    const auto bin = home_.path() + "/bin/";
    writeFile(bin + "link", "#!/bin/sh\nprintf '\\033]8;;https://example.com/marked\\033\\\\docs\\033]8;;\\033\\\\\\n'\nprintf 'https://example.com/%0200d\\n' 0\n", true);
    writeFile(bin + "track", "#!/bin/sh\nstty -echo -icanon\nprintf '\\033[?1003h\\033[?1006h'\ncat -v\n", true);
    const QString longOne = "https://example.com/" + QString(200, '0');
    Browser browser;
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.run("link");
    const auto cell = [&](int x, int y) {
      const auto rect = static_cast<QQuickItem*>(app.view)->inputMethodQuery(Qt::ImCursorRectangle).toRectF();
      return app.view->mapToScene({20 + rect.width() * x, 8 + rect.height() * (y + 0.5)}).toPoint();
    };
    QTest::mouseClick(app.window, Qt::LeftButton, {}, cell(1, 1));
    QCOMPARE(browser.opened, QStringList());
    QTest::mouseClick(app.window, Qt::LeftButton, kMod, cell(1, 1));
    // The second row of an address that wraps.
    QTest::mouseClick(app.window, Qt::LeftButton, kMod, cell(1, 3));
    QCOMPARE(browser.opened, QStringList({"https://example.com/marked", longOne}));

    auto* address = app.view->findChild<QQuickItem*>("address");
    QTest::mouseMove(app.window, cell(2, 1));
    QVERIFY(!address->isVisible());
    const bool shift = Qt::KeyboardModifiers(kMod) & Qt::ShiftModifier;
    const auto lastKey = shift ? Qt::Key_Shift : Qt::Key_Control;
    QTest::keyPress(app.window, lastKey, shift ? Qt::ControlModifier : Qt::NoModifier);
    QVERIFY(address->isVisible());
    QCOMPARE(app.view->property("linkAddress").toString(), "https://example.com/marked");
    app.shot("link");
    QTest::keyRelease(app.window, lastKey, kMod);
    QVERIFY(!address->isVisible());

    browser.opened.clear();
    app.key(Qt::Key_L, kMod);
    app.key(Qt::Key_Down);
    app.key(Qt::Key_Return);
    QCOMPARE(browser.opened, QStringList("https://example.com/marked"));

    app.type("track");
    app.key(Qt::Key_Return);
    QTRY_VERIFY(app.terminal()->busy());
    QTest::qWait(200);
    QTest::mouseMove(app.window, cell(4, 2));
    QTRY_VERIFY(QString::fromStdString(app.terminal()->output(app.terminal()->commandCount() - 1)).contains("[<35;5;3M"));
    app.key(Qt::Key_C, kCtrl);
  }

  void putsTheNewestAtTheTop() {
    const auto bin = home_.path() + "/bin/";
    const auto line = [](const QByteArray& colour, const QByteArray& text) { return "printf '\\033[48;2;" + colour + "m" + text + "\\033[K\\033[m\\n'\n"; };
    const QByteArray start = "#!/bin/sh\n", red = line("255;0;0", "red"), green = line("0;255;0", "green"), blue = line("0;0;255", "blue");
    writeFile(bin + "two", start + green + blue, true);
    // A red square of three rows.
    writeFile(bin + "image", start + "printf '\\033_Ga=T,f=24,s=1,v=1,c=20,r=3;/wAA\\033\\\\\\n'\n", true);
    writeFile(bin + "long", start + green + "seq 100\n" + red, true);
    writeFile(bin + "hold", start + green + "seq 100\n" + red + "read -r line\n", true);
    App app;
    app.settings.setNewestFirst(true);
    QTRY_VERIFY(app.atPrompt());
    const auto lines = [&] {
      uint16_t rows = 0;
      ghostty_terminal_get(app.terminal()->handle(), GHOSTTY_TERMINAL_DATA_ROWS, &rows);
      return int(rows);
    };
    const auto caret = [&] {
      QInputMethodQueryEvent query(Qt::ImCursorRectangle);
      QCoreApplication::sendEvent(app.view, &query);
      return query.value(Qt::ImCursorRectangle).toRectF();
    };
    const auto cell = caret().size();
    const auto at = [&](int column, int line) {
      return app.view->mapToScene({16 + (column + 0.5) * cell.width(), 8 + (line + 0.5) * cell.height()}).toPoint();
    };
    // The colour that each line has to the right of any text.
    const auto look = [&] {
      const auto picture = app.window->grabWindow();
      QString result;
      for (int line = 0; line < lines(); ++line) {
        const auto colour = picture.pixelColor(at(15, line) * picture.devicePixelRatio());
        result += colour.red() > 200 && colour.green() < 90 ? 'r' : colour.green() > 200 && colour.red() < 90 ? 'g' : colour.blue() > 200 && colour.red() < 90 ? 'b' : '.';
      }
      return result;
    };
    const auto shows = [&](const QString& top) { return look() == top.leftJustified(lines(), '.'); };
    const auto cursorLine = [&] { return qRound((caret().y() - 8) / cell.height()); };

    app.run("image");
    app.run("two");
    QTRY_VERIFY2(shows("..gb.rrr"), qPrintable(look()));
    QCOMPARE(cursorLine(), 0);

    // The arrows go the way they point.
    app.key(Qt::Key_Down, kMod);
    QCOMPARE(app.view->first(), 1);
    app.key(Qt::Key_Down, kMod);
    QCOMPARE(app.view->first(), 0);
    app.key(Qt::Key_Up, kMod);
    QCOMPARE(app.view->first(), 1);
    app.key(Qt::Key_C, kMod);
    QCOMPARE(QGuiApplication::clipboard()->text(), "green\nblue");
    app.key(Qt::Key_Escape);

    // Dragging stays within a command, whatever is next to it.
    QTest::mousePress(app.window, Qt::LeftButton, {}, at(1, 3));
    QTest::mouseMove(app.window, at(2, 0));
    QTest::mouseRelease(app.window, Qt::LeftButton, {}, at(2, 0));
    QCOMPARE(QString::fromStdString(app.terminal()->selectedText()), "far> two\ngreen\nbl");
    QTest::mouseDClick(app.window, Qt::LeftButton, {}, at(1, 2));
    QCOMPARE(QString::fromStdString(app.terminal()->selectedText()), "green");

    // Older commands are further down.
    app.run("long");
    QTRY_VERIFY2(shows("..g"), qPrintable(look()));
    QVERIFY(!app.view->scrolledBack());
    app.key(Qt::Key_End, Qt::ShiftModifier);
    QTRY_VERIFY2(look().endsWith("r.gb.rrr"), qPrintable(look()));
    QVERIFY(app.view->scrolledBack());
    // New output does not move what is being read.
    app.workspace.current()->send("two\r");
    QTRY_COMPARE(app.terminal()->commandCount(), size_t(4));
    QTRY_VERIFY(!app.terminal()->busy());
    QTRY_VERIFY2(look().endsWith("r.gb.rrr"), qPrintable(look()));
    app.view->run("page-up");
    app.key(Qt::Key_Home, Qt::ShiftModifier);
    QTRY_VERIFY2(shows("..gb.g"), qPrintable(look()));
    QVERIFY(!app.view->scrolledBack());

    // A command that is still running shows its end.
    app.workspace.current()->send("hold\r");
    QTRY_VERIFY2(look().endsWith("r."), qPrintable(look()));
    QCOMPARE(cursorLine(), lines() - 1);
    app.key(Qt::Key_Return);
    QTRY_VERIFY2(shows("..g"), qPrintable(look()));
    QCOMPARE(cursorLine(), 0);

    app.workspace.current()->send("printf '\\033[H\\033[2J'\r");
    QTRY_VERIFY2(shows(""), qPrintable(look()));
    app.run("two");
    QTRY_VERIFY2(shows("..gb"), qPrintable(look()));

    // Full-screen programs look as they always do.
    app.workspace.current()->send("printf '\\033[?1049h\\033[H'; image; read -r line; printf '\\033[?1049l'\r");
    QTRY_VERIFY2(shows("rrr"), qPrintable(look()));
    app.key(Qt::Key_Return);
    QTRY_COMPARE(cursorLine(), 0);
    app.settings.setNewestFirst(false);
    QTRY_VERIFY(cursorLine() > 0);
  }

  // Each shell has a prompt of two lines, and runs both here and at the far end
  // of an SSH connection.
  void marksCommandsInRealShells() {
    const auto home = home_.path();
    writeFile(home + "/.bash_profile", "PROMPT_COMMAND='last=$?'\nPS1='\\[\\e[35m\\]user ~\\[\\e[0m\\]\\nfar> '\n");
    writeFile(home + "/.zshrc", "PROMPT=$'%F{magenta}user ~%f\\nfar> '\nRPROMPT=right\n");
    QDir().mkpath(home + "/.config/fish");
    writeFile(home + "/.config/fish/config.fish",
              "function fish_prompt; set_color magenta; echo 'user ~'; set_color normal; echo -n 'far> '; end\nfunction fish_greeting; end\n");
    writeFile(home + "/bin/ssh", "#!/bin/sh\nshift 2\nSHELL=$FAR exec \"$FAR\" -c \"$*\"\n", true);
    writeFile(home + "/settings.json", R"({"markedHosts": ["far.example.com"]})");
    for (const QString name : {"bash", "zsh", "fish"}) {
      const auto shell = QStandardPaths::findExecutable(name, kSystemPath.split(':'));
      if (shell.isEmpty()) continue;
      if (name == "bash" && QProcess::execute(shell, {"-c", "((BASH_VERSINFO[0] * 100 + BASH_VERSINFO[1] >= 404))"}) != 0) {
        qInfo() << shell << "is too old to mark commands";
        continue;
      }
      const auto real = qgetenv("SHELL");
      for (const bool remote : {false, true}) {
        qInfo() << name << (remote ? "over ssh" : "here");
        qputenv(remote ? "FAR" : "SHELL", shell.toUtf8());
        if (remote) qputenv("SHELL", real);
        App app;
        if (remote) app.workspace.openHost({"far", {}, "far.example.com"});
        else if (!app.workspace.current()) app.workspace.newShell();
        QTRY_VERIFY(app.atPrompt());
        app.run("printf 'one\\ntwo'");
        app.run("cd /");
        app.run("sh -c 'exit 3'");
        app.run("echo 'cost in far> '");
        const auto commands = app.terminal()->commands();
        QCOMPARE(commands.size(), 4u);
        QCOMPARE(commands[0].text, "printf 'one\\ntwo'");
        QCOMPARE(app.terminal()->output(0), "one\ntwo");
        QCOMPARE(app.terminal()->output(0, true).substr(0, 12), "user ~\nfar> ");
        QCOMPARE(app.terminal()->output(1), "");
        QCOMPARE(commands[2].status.value_or(-1), 3);
        QCOMPARE(app.terminal()->lastStatus().value_or(-1), 0);
        QCOMPARE(commands[3].status.value_or(-1), 0);
        QCOMPARE(app.terminal()->output(3), "cost in far>");
        app.type("sleep 5");
        app.key(Qt::Key_Return);
        QTRY_VERIFY(app.terminal()->busy());
        app.key(Qt::Key_C, kCtrl);
        QTRY_VERIFY(app.atPrompt());
        QCOMPARE(app.terminal()->commandCount(), 5u);
        while (app.workspace.current()) app.workspace.closeTerminal();
      }
      qputenv("SHELL", real);
    }
  }

  void jumpsAndCopies() {
    App app;
    QVERIFY(app.view);
    QTRY_VERIFY(app.atPrompt());
    app.run("echo one");
    app.run("printf 'a\\nb\\nc\\n'");
    app.run("true");

    app.key(Qt::Key_Up, kMod);
    app.key(Qt::Key_Up, kMod);
    QCOMPARE(app.view->first(), 1);
    app.key(Qt::Key_C, kMod);
    QCOMPARE(QGuiApplication::clipboard()->text(), "a\nb\nc");
    QCOMPARE(app.message(), "3 lines copied");

    app.key(Qt::Key_Up, kModShift);
    QCOMPARE(app.view->first(), 0);
    QCOMPARE(app.view->last(), 1);
    app.key(Qt::Key_C, kMod);
    QCOMPARE(QGuiApplication::clipboard()->text(), "far> echo one\none\nfar> printf 'a\\nb\\nc\\n'\na\nb\nc");

    // Typing goes back to the prompt.
    app.type("x");
    QCOMPARE(app.view->first(), -1);
    app.settings.setTheme("light");
    app.key(Qt::Key_Up, kMod);
    app.key(Qt::Key_Up, kMod);
  }

  void hidesSecretsInCopies() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.settings.setRedact(true);
    app.settings.setRedactWith("patterns");
    QVERIFY(app.settings.addRedactRule({"Mail", "glob", "*@example.com"}).isEmpty());
    QVERIFY(!app.settings.addRedactRule({"Two", "glob", "two words"}).isEmpty());
    app.run("echo DB_PASSWORD=hunter22 jo@example.com");
    app.key(Qt::Key_C, kMod);
    QCOMPARE(QGuiApplication::clipboard()->text(), "DB_PASSWORD=******** **************");
    QCOMPARE(app.message(), "1 line copied, 2 hidden");

    app.settings.setRedact(false);
    app.key(Qt::Key_C, kMod);
    QCOMPARE(QGuiApplication::clipboard()->text(), "DB_PASSWORD=hunter22 jo@example.com");
  }

  void keepsRedactionRules() {
    // Globs that older versions kept in the settings move to the rules file
    // when there is one.
    writeFile(Settings::directory() + "/settings.json", R"({"redactPatterns": ["*@example.com"]})");
    const RedactRule mail{"*@example.com", "glob", "*@example.com"};
    {
      Settings settings;
      QVERIFY(!QFile::exists(settings.rulesPath()));
      QCOMPARE(settings.redactRules(), QList(stockRules()) << mail);
      settings.setRedact(true);
      QVERIFY(QFile::exists(settings.rulesPath()));
    }
    QFile file(Settings::directory() + "/settings.json");
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(!file.readAll().contains("redactPatterns"));

    Settings settings;
    QCOMPARE(settings.redactRules(), QList(stockRules()) << mail);
    QVERIFY(!settings.addRedactRule({"Broken", "regex", "(abc"}).isEmpty());
    QVERIFY(!settings.addRedactRule({"", "glob", "x*"}).isEmpty());
    const RedactRule orders{"Orders", "regex", R"(ORD-\d+)"}, keys{"Keys", "regex", R"(KEY-\d+)", false};
    QVERIFY(settings.addRedactRule(orders).isEmpty());
    QVERIFY(settings.changeRedactRule(0, keys).isEmpty());
    QVERIFY(settings.removeRedactRule(1).isEmpty());
    QCOMPARE(settings.redactRules().size(), stockRules().size() + 1);
    QCOMPARE(settings.redactRules().first(), keys);
    QCOMPARE(Settings().redactRules(), settings.redactRules());

    // Restoring puts back the stock rules and keeps the user's own.
    QVERIFY(settings.restoreRedactRules().isEmpty());
    QCOMPARE(settings.redactRules(), QList(stockRules()) << keys << mail << orders);

    // A rules file that does not read is never written over.
    writeFile(settings.rulesPath(), "{");
    Settings broken;
    QCOMPARE(broken.redactRules(), stockRules());
    QVERIFY(!broken.addRedactRule(orders).isEmpty());
    QFile rules(settings.rulesPath());
    QVERIFY(rules.open(QIODevice::ReadOnly));
    QCOMPARE(rules.readAll(), "{");
  }

  void showsRedactionRules() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.settings.setRedact(true);
    auto* preferences = app.window->property("preferences").value<Preferences*>();
    QVERIFY(preferences->applies("redact-rules"));
    QCOMPARE(preferences->rows("redact-rules").size(), stockRules().size());
    QVERIFY(preferences->add("redact-rules", {"glob", "Mail", "*@example.com"}).isEmpty());
    const auto last = int(stockRules().size());
    QCOMPARE(preferences->rows("redact-rules")[last].toMap()["values"].toStringList(), QStringList({"glob", "Mail", "*@example.com"}));
    QVERIFY(preferences->change("redact-rules", last, {"glob", "Mail", "*@example.org"}).isEmpty());
    preferences->enable("redact-rules", last, false);
    QCOMPARE(app.settings.redactRules()[last], (RedactRule{"Mail", "glob", "*@example.org", false}));
    QCOMPARE(preferences->rows("redact-rules")[last].toMap()["on"], false);

    // Each model says what it weighs, and one is recommended.
    app.settings.setRedactWith("model");
    QVERIFY(preferences->applies("redact-model"));
    QVERIFY(preferences->applies("download-model"));
    QVERIFY(!preferences->applies("remove-model"));
    QCOMPARE(preferences->value("redact-model"), LocalModel::recommended());
    const auto options = preferences->options("redact-model");
    QCOMPARE(options.size(), LocalModel::offers().size() + 1);
    QCOMPARE(std::count_if(options.begin(), options.end(), [](const QVariant& option) { return option.toList()[1].toString().contains("(recommended)"); }), 1);
  }

  void recommendsModels() {
    constexpr qint64 gib = qint64(1) << 30;
    QCOMPARE(LocalModel::recommended(8 * gib, true), "llama3.2-3b");
    QCOMPARE(LocalModel::recommended(16 * gib, true), "llama3.2-3b");
    QCOMPARE(LocalModel::recommended(24 * gib, true), "llama3.2-3b");
    QCOMPARE(LocalModel::recommended(32 * gib, true), "qwen2.5-7b");
    QCOMPARE(LocalModel::recommended(8 * gib, false), "llama3.2-3b");
    QCOMPARE(LocalModel::recommended(64 * gib, false), "llama3.2-3b");
    for (const auto& offer : LocalModel::offers()) QVERIFY(offer.url.startsWith("https://huggingface.co/") && offer.sha256.size() == 64);
  }

  void trailsFollowJumpsOnly() {
    const QSizeF cell(10, 20);
    for (const QString style : {"smear", "comet", "sparks", "echo", "ripple"}) {
      CursorTrail trail;
      double now = 0;
      const auto at = [&](int column, int line) {
        trail.follow(QRectF(QPointF(column * cell.width(), line * cell.height()), cell), cell, style, false, now);
        now += 0.016;
      };
      for (int column = 0; column < 20; ++column) at(column, 0);
      QVERIFY2(trail.triangles().empty(), qPrintable(style));
      at(19, 10);
      QVERIFY2(!trail.triangles().empty() && trail.moving(), qPrintable(style));
      for (int i = 0; i < 200; ++i) at(19, 10);
      QVERIFY2(trail.triangles().empty() && !trail.moving(), qPrintable(style));
    }
  }

  void readsCursorSettings() {
    writeFile(home_.path() + "/settings.json", R"({"cursorTrail": "long", "cursorColour": "pink"})");
    Settings settings;
    settings.load();
    QCOMPARE(settings.cursorTrail(), "smear");
    QCOMPARE(settings.cursorTrailLength(), "long");
    QCOMPARE(settings.terminalColours().cursor.r, QColor(settings.projectColours()[4].toString()).red());
    settings.setCursorColour("#123456");
    QCOMPARE(settings.terminalColours().cursor.b, 0x56);
    QCOMPARE(cursorLight("blink", 0.6, 1).level, 0);
    QCOMPARE(cursorLight("glow", 0, 1).glow, 0);
    QVERIFY(cursorLight("pulse", 0.75, 1).level > 0.2);
  }

  void hasVimKeys() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.settings.setKeymapName("vim");
    // Keys in the set's chords still reach the program on their own.
    app.type("ls");
    QTRY_COMPARE(app.cursor(), 7);
    auto* first = app.workspace.current();
    app.key(Qt::Key_W, kCtrl);
    app.type("s");
    QTRY_VERIFY(app.atPrompt());
    QCOMPARE(app.workspace.panes().size(), 2);
    QVERIFY(app.workspace.current() != first);
    // The prefix twice is the program's.
    app.type("ab cd");
    QTRY_COMPARE(app.cursor(), 10);
    app.key(Qt::Key_W, kCtrl);
    app.key(Qt::Key_W, kCtrl);
    QTRY_COMPARE(app.cursor(), 8);
  }

  void choosesFromTheCommandList() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.run("echo one");
    app.run("echo two");
    app.key(Qt::Key_J, kMod);
    app.type("one");
    app.key(Qt::Key_Return);
    QCOMPARE(app.view->first(), 0);
    QVERIFY(app.view->hasActiveFocus());
  }

  void splitsTheWindow() {
    const auto length = [](const Session* session, GhosttyTerminalData what) {
      uint16_t size = 0;
      if (session->terminal()) ghostty_terminal_get(session->terminal()->handle(), what, &size);
      return int(size);
    };
    const auto columns = [&](const Session* session) { return length(session, GHOSTTY_TERMINAL_DATA_COLS); };
    const auto rows = [&](const Session* session) { return length(session, GHOSTTY_TERMINAL_DATA_ROWS); };
    QDir().mkpath(home_.path() + "/logs");
    int wide = 0, high = 0;
    {
      App app;
      QTRY_VERIFY(app.atPrompt());
      auto* first = app.workspace.current();
      wide = columns(first);
      high = rows(first);
      app.run("cd logs");
      app.key(Qt::Key_D, kMod);
      QTRY_VERIFY(app.atPrompt());
      auto* second = app.workspace.current();
      QVERIFY(second != first);
      QCOMPARE(app.workspace.panes().size(), 2);
      QTRY_VERIFY(columns(first) < wide / 2 + 1 && columns(second) < wide / 2 + 1);
      QCOMPARE(rows(first), high);
      app.run("basename \"$PWD\"");
      QCOMPARE(app.terminal()->output(0), "logs");
      QCOMPARE(app.pane()->session(), second);
      QVERIFY(app.pane()->hasActiveFocus());

      app.key(Qt::Key_D, kModShift);
      QTRY_VERIFY(app.atPrompt());
      auto* third = app.workspace.current();
      QTRY_VERIFY(rows(second) < high / 2 + 1 && rows(third) < high / 2 + 1);
      QCOMPARE(rows(first), high);
      app.shot("splits");

      // Output goes on arriving in all of them, and only one gets the keys.
      app.key(Qt::Key_Left, kSplit);
      QCOMPARE(app.workspace.current(), first);
      QVERIFY(app.pane()->hasActiveFocus());
      app.run("echo left");
      QCOMPARE(third->terminal()->commandCount(), size_t(0));
      app.key(Qt::Key_Right, kSplit);
      QCOMPARE(app.workspace.current(), second);
      app.key(Qt::Key_Down, kSplit);
      QCOMPARE(app.workspace.current(), third);
      app.key(Qt::Key_Down, kSplit);
      QCOMPARE(app.workspace.current(), third);
      app.key(Qt::Key_Up, kSplit);
      QCOMPARE(app.workspace.current(), second);

      const auto before = rows(second);
      app.key(Qt::Key_Equal, kSplit);
      QTRY_VERIFY(rows(second) > before);
      const auto scene = [&](qreal x, qreal y) { return app.window->contentItem()->mapFromItem(app.pane()->parentItem(), QPointF(x * app.pane()->parentItem()->width(), y * app.pane()->parentItem()->height())).toPoint(); };
      QTest::mousePress(app.window, Qt::LeftButton, {}, scene(0.5, 0.2) - QPoint(1, 0));
      QTest::mouseMove(app.window, scene(0.6, 0.2));
      QTest::mouseMove(app.window, scene(0.75, 0.2));
      QTest::mouseRelease(app.window, Qt::LeftButton, {}, scene(0.75, 0.2));
      QTRY_VERIFY(columns(first) > wide * 7 / 10 && columns(second) < wide * 3 / 10);
      QTest::mouseClick(app.window, Qt::LeftButton, {}, scene(0.2, 0.5));
      QCOMPARE(app.workspace.current(), first);

      app.key(Qt::Key_Return, kModShift);
      QCOMPARE(app.workspace.panes().size(), 1);
      QTRY_COMPARE(columns(first), wide);
      app.key(Qt::Key_Return, kModShift);
      QCOMPARE(app.workspace.panes().size(), 3);
      QTRY_VERIFY(columns(first) < wide * 8 / 10);

      // One that isn't split has the window to itself.
      app.key(Qt::Key_T, kMod);
      QTRY_VERIFY(app.atPrompt());
      QCOMPARE(app.workspace.panes().size(), 1);
      QCOMPARE(columns(app.workspace.current()), wide);
      app.key(Qt::Key_1, kNumber);
      QCOMPARE(app.workspace.panes().size(), 3);
      QCOMPARE(app.workspace.current(), first);
    }
    App app;
    QTRY_VERIFY(app.atPrompt());
    QCOMPARE(app.workspace.panes().size(), 3);
    const auto session = [&](int pane) { return app.workspace.panes()[pane].toMap()["session"].value<Session*>(); };
    auto *left = session(0), *above = session(1), *below = session(2);
    QCOMPARE(app.workspace.current(), left);
    QTRY_VERIFY(columns(left) > wide * 7 / 10 && columns(above) < wide * 3 / 10 && rows(above) > rows(below));
    // What closes leaves its room to what it was split with.
    app.key(Qt::Key_W, kMod);
    QCOMPARE(app.workspace.panes().size(), 2);
    QCOMPARE(app.workspace.current(), above);
    QTRY_COMPARE(columns(above), wide);
    QVERIFY(app.pane()->hasActiveFocus());
    app.key(Qt::Key_W, kMod);
    QCOMPARE(app.workspace.current(), below);
    QTRY_COMPARE(rows(below), high);
    QCOMPARE(app.workspace.panes().size(), 1);
    QVERIFY(app.pane()->hasActiveFocus());
  }

  void opensHostsAndTools() {
    writeFile(home_.path() + "/wait", {});
    QDir().mkpath(home_.path() + "/.ssh");
    writeFile(home_.path() + "/.ssh/config", "Host web1 web2\n  User root\nHost staging-web\nHost *.example.com !bad\n");
    writeFile(home_.path() + "/settings.json", R"({"theme": "dark", "opens": "terminals", "hosts": [{"from": "ansible", "path": "~"}, {"from": "ssh-config"}]})");
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.find("web");
    QCOMPARE(app.switcher.rowCount(), 3);
    app.key(Qt::Key_Down);
    app.key(Qt::Key_Up);
    // Sharing the terminal Hord was started from would suspend it.
    QFile pid(home_.path() + "/pid");
    QTRY_VERIFY(pid.size() > 0);
    QVERIFY(pid.open(QIODevice::ReadOnly));
    const auto reader = pid.readAll().trimmed().toInt();
    QCOMPARE(getsid(reader), reader);
    QFile::remove(home_.path() + "/wait");
    QTRY_COMPARE(app.switcher.rowCount(), 5);
    app.key(Qt::Key_Return);
    QTRY_VERIFY(app.atPrompt());
    QCOMPARE(app.workspace.current()->name(), "web1");
    app.run("hostname >/dev/null; echo ok");
    QCOMPARE(app.terminal()->output(0), "ok");
    QTRY_COMPARE(app.workspace.hosts().all().value(0), (RemoteHost{"web2.example.com", "Ansible · webservers", "web2.example.com", {"Ansible · webservers", "Ansible ~"}}));

    QTRY_COMPARE(app.workspace.tools().size(), 1);
    QVERIFY(app.settings.addTool("Resume", "~/bin/claude --resume").isEmpty());
    QCOMPARE(app.workspace.tools()[0].icon, "claude");
    app.settings.removeTool(0);
    const auto logos = QDir(":/logos").entryList();
    QVERIFY(logos.contains("claude.svg"));
    for (const auto& logo : logos) {
      const auto shapes = Logos::shapes(logo.chopped(4)).size();
      QVERIFY2(shapes >= 1 && shapes <= 3, qPrintable(logo));
    }
    app.find("claude");
    app.key(Qt::Key_Return);
    QCOMPARE(app.workspace.current()->icon(), "claude");
    auto* tool = app.workspace.current();
    QTRY_VERIFY(tool->terminal());
    app.key(Qt::Key_Return);
    app.workspace.selectTerminal(1);
    QTRY_COMPARE(tool->state(), "Waiting");
    app.workspace.selectTerminal(3);
    QCOMPARE(tool->state(), "Waiting");
    app.type("y");
    QCOMPARE(tool->state(), "");
  }

  void organisesProjects() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.key(Qt::Key_N, kMod);
    app.type("Web servers");
    app.key(Qt::Key_Return);
    QCOMPARE(app.workspace.projectName(), "Web servers");
    QCOMPARE(app.workspace.projectColour(), 1);
    QTRY_VERIFY(app.atPrompt());
    app.key(Qt::Key_R, kMod);
    app.type("logs");
    app.key(Qt::Key_Return);
    QCOMPARE(app.workspace.current()->name(), "logs");
    QCOMPARE(app.workspace.rowCount(), 4);
    app.key(Qt::Key_W, kMod);
    QVERIFY(!app.workspace.current());
    app.key(Qt::Key_W, kMod);
    QCOMPARE(app.workspace.projectName(), "Home");
  }

  void remembersEachProjectsTerminal() {
    const auto kNumber = Qt::ControlModifier | Qt::AltModifier;
    {
      App app;
      app.workspace.newShell();
      app.workspace.newShell();
      app.workspace.selectTerminal(2);
      app.workspace.newProject("Second");
      QCOMPARE(app.workspace.terminalName(), "Shell");
      app.key(Qt::Key_1, kNumber);
      QCOMPARE(app.workspace.projectName(), "Home");
      QCOMPARE(app.workspace.terminalName(), "Shell 2");
      app.key(Qt::Key_2, kNumber);
      QCOMPARE(app.workspace.projectName(), "Second");
      app.workspace.stepProject(1);
      QCOMPARE(app.workspace.terminalName(), "Shell 2");
      app.key(Qt::Key_3, kNumber);
      QCOMPARE(app.workspace.projectName(), "Home");

      // Closing one before it keeps the same terminal open.
      app.workspace.selectProject(2);
      app.workspace.closeTerminal(1);
      app.workspace.selectRow(0);
      QCOMPARE(app.workspace.terminalName(), "Shell 2");
      app.workspace.selectProject(2);
    }
    App again;
    QCOMPARE(again.workspace.projectName(), "Second");
    again.workspace.selectProject(1);
    QCOMPARE(again.workspace.terminalName(), "Shell 2");
  }

  void arrangesTheProjectList() {
    const auto order = [](const Workspace& workspace) {
      QStringList names;
      for (const auto& project : workspace.projects()) {
        names.append(project.name + ":");
        for (const auto& session : project.sessions) names.append(session->name());
      }
      return names.join(' ');
    };
    {
      App app;
      auto& list = app.workspace;
      list.rename("a");
      list.newShell();
      list.rename("b");
      list.newProject("Web");
      list.rename("c");
      list.newProject("Mail");
      list.rename("d");
      QCOMPARE(order(list), "Home: a b Web: c Mail: d");

      // The terminal in front moves, and stays in front.
      app.workspace.selectProject(1);
      list.moveTerminalBy(-1);
      QCOMPARE(order(list), "Home: b a Web: c Mail: d");
      list.moveTerminalBy(1);
      list.moveTerminalBy(1);
      QCOMPARE(order(list), "Home: a Web: b c Mail: d");
      QCOMPARE(list.projectName(), "Web");
      QCOMPARE(list.terminalName(), "b");
      list.moveTerminalBy(1, 6);
      QCOMPARE(order(list), "Home: a Web: b c Mail: d");
      list.moveProjectBy(-1);
      QCOMPARE(order(list), "Web: b c Home: a Mail: d");
      list.moveProjectBy(1, 0);
      QCOMPARE(list.projectName(), "Web");
      QCOMPARE(list.terminalName(), "b");

      // Rows: Home a Web b c Mail d.
      QCOMPARE(list.dropRow(1, 1), -1);
      QCOMPARE(list.dropRow(1, 2), -1);
      QCOMPARE(list.dropRow(1, 4), 4);
      list.dragRow(1, 4);
      QCOMPARE(order(list), "Home: Web: b a c Mail: d");
      QCOMPARE(list.terminalName(), "b");
      // Rows: Home Web b a c Mail d. A project lands beside another, never in it.
      QCOMPARE(list.dropRow(0, 2), -1);
      QCOMPARE(list.dropRow(0, 4), 5);
      list.dragRow(0, 7);
      QCOMPARE(order(list), "Web: b a c Mail: d Home:");
      QCOMPARE(list.terminalName(), "b");

      list.toggleProject(0);
      QCOMPARE(list.rowCount(), 4);
      QVERIFY(list.index(0).data(Workspace::CurrentRole).toBool());
      list.selectTerminal(3);
      QCOMPARE(list.terminalName(), "c");
      // Dropped just below a collapsed project, a terminal goes in at its end.
      list.dragRow(2, 1);
      QCOMPARE(order(list), "Web: b a c d Mail: Home:");
      list.moveTerminalTo(2);
      QCOMPARE(order(list), "Web: b a d Mail: Home: c");
      QCOMPARE(list.projectName(), "Home");
      QCOMPARE(list.rowCount(), 4);
    }
    App again;
    QCOMPARE(order(again.workspace), "Web: b a d Mail: Home: c");
    QVERIFY(again.workspace.projects()[0].collapsed);

    // With the mouse: "c" goes above the collapsed project's neighbour.
    auto* view = again.window->findChild<QQuickItem*>("projects");
    const auto row = [&](double at) { return view->mapToScene({40, (0.6 + 2 * at) * view->property("unit").toReal()}).toPoint(); };
    QTest::mousePress(again.window, Qt::LeftButton, {}, row(3.5));
    for (const double at : {3.2, 2.8, 2.1}) QTest::mouseMove(again.window, row(at));
    QCOMPARE(view->property("landing").toInt(), 2);
    again.shot("14-drag");
    again.settings.setTheme("light");
    again.shot("14-drag-light");
    again.settings.setTheme("dark");
    QTest::mouseRelease(again.window, Qt::LeftButton, {}, row(2.1));
    QTRY_COMPARE(order(again.workspace), "Web: b a d Mail: c Home:");
    QCOMPARE(view->property("carried").toInt(), -1);

    again.workspace.toggleProject(0);
    again.key(Qt::Key_K, kMod);
    again.type("Move terminal to");
    again.key(Qt::Key_Return);
    again.type("Web");
    again.key(Qt::Key_Return);
    QCOMPARE(order(again.workspace), "Web: b a d c Mail: Home:");
  }

  void settlesHoweverFastThingsChange() {
    App app(true);
    auto* rows = app.window->findChild<QQuickItem*>("projects")->findChild<QQuickItem*>("rows");
    const auto settled = [&] {
      const auto* content = rows->property("contentItem").value<QQuickItem*>();
      int shown = 0;
      for (const auto* row : content->childItems()) {
        const auto index = row->property("index");
        if (!index.isValid() || index.toInt() < 0) continue;
        if (row->opacity() != 1 || row->x() != 0 || row->y() != index.toInt() * row->height()) return false;
        ++shown;
      }
      return shown == app.workspace.rowCount();
    };
    QTRY_VERIFY(settled());
    app.workspace.newShell();
    QVERIFY(app.pane()->opacity() < 1);
    // Programs are told the size, so that must not be animated.
    QCOMPARE(app.pane()->size(), app.pane()->parentItem()->size());
    app.workspace.newShell();
    app.workspace.newProject("Second");
    app.workspace.newShell();
    QTest::qWait(30);
    app.shot("40-arriving");
    app.workspace.closeTerminal(1);
    app.workspace.moveTerminalBy(-1);
    app.workspace.toggleProject(0);
    app.workspace.toggleProject(0);
    app.workspace.moveProjectBy(-1);
    QTRY_VERIFY(settled());
    QTRY_COMPARE(app.pane()->opacity(), 1.0);
    app.shot("41-arrived");
  }

  void opensThePreferredTool() {
    App app;
    QTRY_VERIFY(app.workspace.toolNames().contains("Claude Code"));
    app.settings.addTool("Mine", "echo mine");
    app.key(Qt::Key_T, kModShift);
    QCOMPARE(app.workspace.terminalName(), "Mine");
    app.settings.setTool("Claude Code");
    app.key(Qt::Key_T, kModShift);
    QCOMPARE(app.workspace.terminalName(), "Claude Code");
  }

  void selectsOnlyWhenDragged() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.run("echo one two");
    const auto at = [&](double x) { return app.view->mapToScene({x, app.view->height() / 20}).toPoint(); };
    const auto selected = [&] {
      GhosttySelection selection{};
      return ghostty_terminal_get(app.terminal()->handle(), GHOSTTY_TERMINAL_DATA_SELECTION, &selection) == GHOSTTY_SUCCESS;
    };
    QTest::mousePress(app.window, Qt::LeftButton, {}, at(40));
    QTest::mouseMove(app.window, at(41));
    QVERIFY(!selected());
    QTest::mouseMove(app.window, at(140));
    QVERIFY(selected());
    QTest::mouseRelease(app.window, Qt::LeftButton, {}, at(140));
    QVERIFY(selected());
    QTest::mouseClick(app.window, Qt::LeftButton, {}, at(40));
    QVERIFY(!selected());
  }

  void actsOnOtherProjects() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.workspace.newProject("Web");
    app.workspace.newShell();
    app.workspace.newProject("Mail");
    // Rows: Home, its shell, Web, its two shells, Mail, its shell.
    QCOMPARE(app.workspace.rowCount(), 7);
    app.workspace.selectRow(1);
    app.workspace.rename("logs", 4);
    QCOMPARE(app.workspace.terminalName(4), "logs");
    app.workspace.renameProject("Servers", 3);
    app.workspace.setProjectColour(5, 2);
    QCOMPARE(app.workspace.projects()[1].name, "Servers");
    QCOMPARE(app.workspace.projects()[1].colour, 5);
    app.workspace.closeTerminal(4);
    QCOMPARE(app.workspace.projects()[1].sessions.size(), 1u);
    app.workspace.closeProject(2);
    QCOMPARE(app.workspace.projectCount(), 2);
    QCOMPARE(app.workspace.projectName(), "Home");
    QTRY_VERIFY(app.atPrompt());
    // A project before the open one.
    app.workspace.selectRow(3);
    app.workspace.closeProject(0);
    QCOMPARE(app.workspace.projectName(), "Mail");
    QVERIFY(app.workspace.current());
    app.workspace.closeProject(0);
    QCOMPARE(app.workspace.projectCount(), 1);
  }

  void resizesTheProjectList() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    auto* list = app.window->findChild<QQuickItem*>("projects");
    const auto unit = app.window->property("unit").toReal();
    const auto drag = [&](qreal to) {
      const int y = int(list->mapToScene({0, list->height() / 2}).y());
      const int from = int(list->width()) - 2;
      QTest::mousePress(app.window, Qt::LeftButton, {}, {from, y});
      for (int i = 1; i <= 8; ++i) QTest::mouseMove(app.window, {from + int(to - from) * i / 8, y}, 10);
      QTest::mouseRelease(app.window, Qt::LeftButton, {}, {int(to), y});
    };
    drag(unit * 20);
    QTRY_VERIFY(qAbs(list->width() - unit * 20) < 4);
    drag(unit * 2);
    QTRY_VERIFY(app.settings.compactProjects());
    const auto compact = list->width();
    QVERIFY(compact < unit * 5);
    app.settings.stepProjectWidth(1);
    QVERIFY(qAbs(list->width() - unit * 20) < 4);
    for (int i = 0; i < 9; ++i) app.settings.stepProjectWidth(-1);
    QCOMPARE(list->width(), compact);
    app.key(Qt::Key_B, kModShift);
    QVERIFY(!app.settings.compactProjects());
    app.key(Qt::Key_B, kMod);
    QCOMPARE(list->width(), 0);
  }

  void keepsTerminalsRunning() {
    QByteArray id;
    {
      App app;
      app.settings.setKeepRunning(true);
      QTRY_VERIFY(app.atPrompt());
      app.run("kept=yes; echo before");
      QTest::qWait(50);
    }
    {
      App app;
      QTRY_VERIFY(app.terminal() && app.terminal()->commandCount() == 1);
      QCOMPARE(app.terminal()->output(0), "before");
      app.run("echo $kept");
      QCOMPARE(app.terminal()->output(1), "yes");
      app.settings.setKeepRunning(false);
      app.settings.setOpens("projects");
      QTest::qWait(50);
    }
    // Its program ended with the window, so only the project is left.
    App app;
    QCOMPARE(app.workspace.projectCount(), 1);
    QVERIFY(!app.workspace.current());
    app.shot("15-empty");
    app.settings.setFontSize(56);
    app.shot("15-empty-56");
    app.settings.setFontSize(28);
    app.key(Qt::Key_Return);
    QTRY_VERIFY(app.atPrompt());
    QCOMPARE(app.terminal()->commandCount(), size_t(0));
  }

  void bringsBackEarlierOutput() {
    const QDir history(home_.path() + "/history");
    const auto work = QFileInfo(home_.path()).canonicalFilePath() + "/work";
    QDir().mkpath(work);
    {
      App app;
      QTRY_VERIFY(app.atPrompt());
      app.run("cd " + work);
      app.run("echo before");
      app.workspace.newShell();
      QTRY_VERIFY(app.atPrompt());
      app.run("echo other");
    }
    const auto saved = history.entryInfoList(QDir::Files);
    QCOMPARE(saved.size(), 2);
    for (const auto& file : saved) QCOMPARE(file.permissions() & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther), QFile::Permissions());
    {
      // The second is in front. The first is not started, and is kept.
      App app;
      QTRY_VERIFY(app.atPrompt());
      QCOMPARE(app.terminal()->output(0), "other");
      app.workspace.closeTerminal();
      QCOMPARE(history.entryList(QDir::Files).size(), 1);
    }
    {
      App app;
      QTRY_VERIFY(app.atPrompt());
      QCOMPARE(app.terminal()->output(1), "before");
      app.run("pwd");
      QCOMPARE(app.terminal()->commandCount(), size_t(3));
      QCOMPARE(app.terminal()->output(2), work.toStdString());
      QCOMPARE(app.terminal()->output(1), "before");
      app.shot("15-restored");
      app.settings.setOpens("projects");
    }
    QCOMPARE(history.entryList(QDir::Files).size(), 0);
  }

  void readsAChosenListAsProjects() {
    writeFile(home_.path() + "/settings.json", R"({"opens": "chosen", "startProjects": [{"name": "Notes"}]})");
    Settings settings;
    settings.load();
    QCOMPARE(settings.opens(), "projects");
  }

  void remembersTheWindow() {
    {
      App app;
      app.window->setGeometry(40, 50, 700, 500);
      QTRY_COMPARE(app.workspace.window()["width"].toInt(), 700);
      app.window->showMaximized();
      QTRY_COMPARE(app.workspace.window()["state"].toString(), "maximised");
      QCOMPARE(app.workspace.window()["width"].toInt(), 700);
    }
    const auto opened = [](const QString& wanted) {
      Settings settings;
      if (!wanted.isEmpty()) settings.setWindow(wanted);
      Workspace workspace(&settings);
      Switcher switcher(&workspace, &settings);
      QQmlEngine engine;
      const auto window = openWindow(engine, settings, workspace, switcher);
      return std::pair(window->windowStates(), window->geometry());
    };
    QCOMPARE(opened({}).first, Qt::WindowMaximized);
    QCOMPARE(opened("full-screen").first, Qt::WindowFullScreen);
    QCOMPARE(opened("last").first, Qt::WindowMaximized);
    {
      App app;
      app.window->showNormal();
      app.window->setGeometry(40, 50, 700, 500);
      QTRY_COMPARE(app.workspace.window()["state"].toString(), "normal");
      QTRY_COMPARE(app.workspace.window()["width"].toInt(), 700);
    }
    QCOMPARE(opened({}).second, QRect(40, 50, 700, 500));
  }

  void holdsToCloseAndQuit() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    // The switches from before there was a choice still count.
    QCOMPARE(app.settings.closeTerminal(), "press");
    QCOMPARE(app.settings.closeHord(), "press");
    const auto keys = QKeySequence(app.settings.menuShortcut("close-terminal")).toString(QKeySequence::NativeText);
    QCOMPARE(Preferences(&app.settings, &app.workspace).options("close-terminal").value(1).toList().value(1).toString(), "Double press " + keys);
    app.settings.setCloseTerminal("hold");
    app.settings.setCloseHord("hold");
    app.workspace.newShell();
    app.workspace.newShell();
    const auto left = [&] { return app.workspace.projects()[0].sessions.size(); };
    auto* message = app.window->findChild<QQuickItem*>("hold");

    app.key(Qt::Key_W, kMod);
    QCOMPARE(left(), 3u);
    QVERIFY(message->isVisible());
    app.shot("16-hold");
    app.settings.setTheme("light");
    app.settings.setFontSize(56);
    app.shot("16-hold-56");
    app.settings.setTheme("dark");
    app.settings.setFontSize(28);
    QTRY_VERIFY(!message->isVisible());

    // Held down, it closes one terminal and no more.
    QTest::keyPress(app.window, Qt::Key_W, kMod);
    const auto repeat = [&] {
      QKeyEvent again(QEvent::KeyPress, Qt::Key_W, kMod, "w", true);
      QCoreApplication::sendEvent(app.window, &again);
    };
    for (int i = 0; i < 16; ++i) {
      QTest::qWait(100);
      repeat();
    }
    QCOMPARE(left(), 2u);
    QVERIFY(!message->isVisible());
    QTest::keyRelease(app.window, Qt::Key_W, kMod);

    // Choosing it any other way needs no holding.
    app.find("Close terminal");
    app.key(Qt::Key_Return);
    QCOMPARE(left(), 1u);

    // Each of the two has a setting of its own.
    app.settings.setCloseTerminal("press");
    app.workspace.newShell();
    app.key(Qt::Key_W, kMod);
    QCOMPARE(left(), 1u);
    QVERIFY(!message->isVisible());

    QSignalSpy quits(&app.engine, &QQmlEngine::quit);
    QTest::keyPress(app.window, Qt::Key_Q, kMod);
    QVERIFY(message->isVisible());
    QCOMPARE(quits.size(), 0);
    QTRY_COMPARE(quits.size(), 1);
    QTest::keyRelease(app.window, Qt::Key_Q, kMod);

    // Pressed once, it only says what to do. Pressed again soon, it acts.
    app.settings.setCloseTerminal("double");
    app.workspace.newShell();
    app.key(Qt::Key_W, kMod);
    QCOMPARE(left(), 2u);
    QVERIFY(message->isVisible());
    app.shot("16-double");
    app.key(Qt::Key_W, kMod);
    QCOMPARE(left(), 1u);
    QVERIFY(!message->isVisible());
    app.workspace.newShell();
    app.key(Qt::Key_W, kMod);
    QTest::qWait(1000);
    app.key(Qt::Key_W, kMod);
    QCOMPARE(left(), 2u);
    app.key(Qt::Key_W, kMod);
    QCOMPARE(left(), 1u);

    app.settings.setCloseHord("double");
    app.key(Qt::Key_Q, kMod);
    QVERIFY(message->isVisible());
    QCOMPARE(quits.size(), 1);
    app.key(Qt::Key_Q, kMod);
    QCOMPARE(quits.size(), 2);
  }

  void keepsTerminalsOnlyWhenRestoringThem() {
    const auto running = [this] { return QDir(home_.path() + "/run").entryList(QDir::System | QDir::Files).size(); };
    {
      App app;
      app.settings.setKeepRunning(true);
      QTRY_VERIFY(app.atPrompt());
      app.settings.setOpens("projects");
      QVERIFY(!app.settings.keepRunning());
      QTest::qWait(50);
    }
    QTRY_COMPARE(running(), 0);
    {
      App app;
      QVERIFY(!app.workspace.current());
      app.settings.setOpens("terminals");
      QVERIFY(app.settings.keepRunning());
      app.key(Qt::Key_Return);
      QTRY_VERIFY(app.atPrompt());
      QTest::qWait(50);
    }
    QCOMPARE(running(), 1);
    // Left running, then not to be brought back.
    writeFile(home_.path() + "/settings.json", R"({"opens": "projects", "keepRunning": true})");
    App app;
    QCOMPARE(app.workspace.projectCount(), 1);
    QVERIFY(!app.workspace.current());
    QTRY_COMPARE(running(), 0);
  }

  void endsKeptTerminalsNobodyOpened() {
    const auto running = [this] { return QDir(home_.path() + "/run").entryList(QDir::System | QDir::Files).size(); };
    {
      App app;
      app.settings.setKeepRunning(true);
      QTRY_VERIFY(app.atPrompt());
      app.workspace.newShell();
      QTRY_VERIFY(app.atPrompt());
      app.workspace.select(0, 0);
      QTest::qWait(50);
    }
    QCOMPARE(running(), 2);
    writeFile(home_.path() + "/settings.json", R"({"opens": "terminals"})");
    {
      App app;
      auto* other = app.workspace.projects()[0].sessions[1].get();
      QTRY_VERIFY(other->terminal() && app.terminal());
      // Reconnecting in the background leaves its size alone.
      uint16_t columns = 0;
      ghostty_terminal_get(other->terminal()->handle(), GHOSTTY_TERMINAL_DATA_COLS, &columns);
      QVERIFY(columns != 80);
      app.workspace.selectTerminal(2);
      app.workspace.closeTerminal();
      QTRY_COMPARE(running(), 1);
    }
    QTRY_COMPARE(running(), 0);
  }

  void asksBeforeAPasteThatRuns() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    QGuiApplication::clipboard()->setText("echo one\necho two\n");
    app.key(Qt::Key_V, kMod);
    QVERIFY(!app.view->hasActiveFocus());
    app.key(Qt::Key_Escape);
    QTest::qWait(50);
    QCOMPARE(app.cursor(), 5);
    app.key(Qt::Key_V, kMod);
    app.key(Qt::Key_Return);
    QTRY_VERIFY(app.terminal()->commandCount() > 0 && app.atPrompt());
    QVERIFY(app.view->hasActiveFocus());
  }

  void pastesFilesAndImagesAsPaths() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    const auto paste = [&](QMimeData* data) {
      const auto before = app.terminal()->commandCount();
      QGuiApplication::clipboard()->setMimeData(data);
      app.type("printf '[%s]\\n' ");
      app.key(Qt::Key_V, kMod);
      app.key(Qt::Key_Return);
      if (!QTest::qWaitFor([&] { return app.terminal()->commandCount() == before + 1 && app.atPrompt(); })) return QString();
      return QString::fromStdString(app.terminal()->output(before));
    };
    auto* files = new QMimeData;
    files->setUrls({QUrl::fromLocalFile("/a/it's here.txt"), QUrl::fromLocalFile("/b/plain.txt")});
    files->setText("it's here.txt");
    QCOMPARE(paste(files), "[/a/it's here.txt]\n[/b/plain.txt]");

    const auto pastes = home_.path() + "/pastes";
    QDir().mkpath(pastes);
    QFile old(pastes + "/hord-paste-old.png");
    QVERIFY(old.open(QIODevice::WriteOnly) && old.setFileTime(QDateTime::currentDateTime().addDays(-2), QFileDevice::FileModificationTime));
    old.close();
    QImage image(3, 2, QImage::Format_RGB32);
    image.fill(Qt::red);
    auto* picture = new QMimeData;
    picture->setImageData(image);
    const auto path = paste(picture).chopped(1).mid(1);
    QVERIFY(path.startsWith(pastes + "/hord-paste-"));
    QCOMPARE(QImage(path).size(), image.size());
    QCOMPARE(QFileInfo(path).permissions() & ~(QFile::ReadUser | QFile::WriteUser), QFile::ReadOwner | QFile::WriteOwner);
    QCOMPARE(QFileInfo(pastes).permissions() & ~(QFile::ReadUser | QFile::WriteUser | QFile::ExeUser), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QVERIFY(!old.exists());

    app.type("printf '[%s]\\n' ");
    QMimeData dropped;
    dropped.setText("dropped");
    const auto at = app.view->mapToScene({app.view->width() / 2, app.view->height() / 2});
    // The Qt in Debian only has the constructor that newer ones deprecate.
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, &dropped, Qt::LeftButton, {});
    QT_WARNING_POP
    QCoreApplication::sendEvent(app.window, &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(at, Qt::CopyAction, &dropped, Qt::LeftButton, {});
    QCoreApplication::sendEvent(app.window, &drop);
    const auto before = app.terminal()->commandCount();
    app.key(Qt::Key_Return);
    QTRY_VERIFY(app.terminal()->commandCount() == before + 1 && app.atPrompt());
    QCOMPARE(app.terminal()->output(before), "[dropped]");
  }

  void keepsTheOtherWindowsSize() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    for (const auto* name : {"settings", "guide", "about"}) {
      app.settings.setFontSize(16);
      QMetaObject::invokeMethod(app.window, "run", QVariant(QString(name)), QVariant(-1));
      QPointer window = app.window->findChild<QQuickWindow*>(name);
      QVERIFY2(QTest::qWaitForWindowExposed(window), name);
      const auto size = window->size();
      // A tiling window manager would keep the window as it is, and lay nothing out again.
      app.settings.setFontSize(18);
      QTest::qWait(50);
      QVERIFY2(window->size() == size, name);
      window->close();
    }
  }

  void hasSettings() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.key(Qt::Key_Comma, kMod);
    QPointer window = app.window->findChild<QQuickWindow*>("settings");
    QVERIFY(QTest::qWaitForWindowActive(window));
    const auto press = [&](Qt::Key key, Qt::KeyboardModifiers modifiers = {}) { QTest::keyClick(window, key, modifiers); };
    const auto type = [&](const QString& text) {
      for (const QChar c : text) QTest::keyClick(window, c.toLatin1());
    };

    // General, then Appearance.
    app.settings.setOpens("projects");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.opens(), "terminals");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.window(), "maximised");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QVERIFY(app.settings.keepRunning());
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.closeTerminal(), "double");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.closeHord(), "double");
    app.settings.setKeepRunning(false);
    const auto open = [&](const char* page) { QMetaObject::invokeMethod(window, "open", QVariant(page)); };
    open("general");
    press(Qt::Key_Right);
    // Past the tabs of the page, to the pictures.
    press(Qt::Key_Tab);
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.theme(), "system");
    for (int i = 0; i < 5; ++i) press(Qt::Key_Tab);
    press(Qt::Key_Return);
    QCOMPARE(app.settings.fontSize(), 29);
    press(Qt::Key_Tab);
    press(Qt::Key_Tab);
    press(Qt::Key_Return);
    QCOMPARE(app.settings.transparency(), 5);
    QCOMPARE(app.settings.glass()["ground"].value<QColor>().alphaF(), 0.95f);
    QFile saved(app.settings.path());
    QTRY_VERIFY(saved.exists());
    QVERIFY(saved.open(QIODevice::ReadOnly));
    QVERIFY(!saved.readAll().contains("keys"));

    // A tab of a page opens by its own name.
    open("cursor");
    QCOMPARE(window->property("page").toString(), "appearance");
    QCOMPARE(window->property("tab").toString(), "cursor");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.cursor(), "bar");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.cursorColour(), "teal");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.cursorBlink(), "on");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.cursorAnimation(), "fade");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.cursorTrail(), "smear");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QCOMPARE(app.settings.cursorTrailLength(), "long");
    open("project-list");
    press(Qt::Key_Tab);
    press(Qt::Key_Right);
    QVERIFY(app.settings.compactProjects());
    press(Qt::Key_Left);
    open("behaviour");
    press(Qt::Key_Tab);
    press(Qt::Key_Space);
    QVERIFY(!app.settings.markCommands());

    // Remotes: the inventory set up for the test is read, and another can be added.
    open("hosts");
    QTRY_COMPARE(app.workspace.hostStatus(), QStringList("2 hosts"));
    const auto tab = [&](int times) {
      for (int i = 0; i < times; ++i) press(Qt::Key_Tab);
    };
    // One Add button, with a menu of the kinds of source.
    tab(2);
    press(Qt::Key_Return);
    press(Qt::Key_Escape);
    QTRY_COMPARE(window->activeFocusItem()->property("text").toString(), "Add…");
    press(Qt::Key_Return);
    for (int i = 0; i < 6; ++i) press(Qt::Key_Down);
    press(Qt::Key_Return);
    type("/nowhere");
    press(Qt::Key_Return);
    QCOMPARE(app.settings.hostSources().size(), 1);
    press(Qt::Key_A, Qt::ControlModifier);
    type(home_.path());
    press(Qt::Key_Return);
    QCOMPARE(app.settings.hostSources().size(), 2);
    QTRY_COMPARE(app.workspace.hostStatus(), QStringList({"2 hosts", "2 hosts"}));
    // Marking a whole group covers the hosts in it.
    open("hosts");
    tab(5);
    press(Qt::Key_Return);
    type("ansible web");
    press(Qt::Key_Return);
    QCOMPARE(app.settings.markedHosts(), QStringList("Ansible · webservers"));
    QVERIFY(app.settings.marks("192.0.2.5", app.workspace.hosts().all()[0].groups));
    QVERIFY(!app.settings.marks("192.0.2.5", {}));

    QVERIFY(app.settings.addTool("Mine", "my-tool --chat").isEmpty());
    QVERIFY(app.workspace.toolNames().contains("Mine"));
    press(Qt::Key_Escape);
    QTRY_VERIFY(!window);

    // Edits made in another program apply at once, and neither side loses a
    // change made at the same moment.
    const auto written = [&] {
      QFile file(app.settings.path());
      return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    QTRY_VERIFY(written().contains("my-tool"));
    app.settings.setOptionAsAlt("both");
    writeFile(app.settings.path(), R"({"theme": "dark", "fontSize": 20, "hosts": []})");
    QTRY_COMPARE(app.settings.fontSize(), 20);
    QTRY_VERIFY(app.workspace.hostStatus().isEmpty());
    QCOMPARE(app.settings.optionAsAlt(), "both");
    QTRY_VERIFY(written().contains("optionAsAlt") && written().contains("20"));
  }

  void picksPathsForRemotes() {
    writeFile(home_.path() + "/settings.json", R"({"theme": "dark", "fontSize": 20, "hosts": []})");
    QDir().mkpath(home_.path() + "/project");
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.key(Qt::Key_Comma, kMod);
    QPointer window = app.window->findChild<QQuickWindow*>("settings");
    QVERIFY(QTest::qWaitForWindowActive(window));
    QMetaObject::invokeMethod(window, "open", QVariant("hosts"));
    // Loaders give what they make a place on screen, not a parent object.
    const std::function<QObject*(QQuickItem*, const QString&)> named = [&](QQuickItem* item, const QString& name) -> QObject* {
      for (auto* object : item->children())
        if (object->objectName() == name) return object;
      for (auto* child : item->childItems())
        if (auto* found = named(child, name)) return found;
      return nullptr;
    };
    QPointer<QObject> folders;
    QTRY_VERIFY((folders = named(window->contentItem(), "folderPicker")));
    QTest::keyClick(window, Qt::Key_Tab);
    QTest::keyClick(window, Qt::Key_Return);
    for (int i = 0; i < 6; ++i) QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QPointer pick = qobject_cast<QQuickItem*>(named(window->contentItem(), "pickFolder"));
    QTRY_VERIFY(pick && pick->isVisible());
    QMetaObject::invokeMethod(pick, "clicked");
    QTRY_VERIFY(folders->property("visible").toBool());
    folders->setProperty("selectedFolder", QUrl::fromLocalFile(home_.path() + "/project"));
    QMetaObject::invokeMethod(folders, "accept");
    QTRY_COMPARE(app.settings.hostSources().size(), 1);
    QCOMPARE(app.settings.hostSources()[0].path, "~/project");
    QTRY_VERIFY(window->activeFocusItem() && window->activeFocusItem()->property("text").toString() == "Add…");
  }

  void writesPickedPathsFromHome() {
    const auto home = home_.path();
    const auto path = [](const QString& file) { return Preferences::homeRelative(QUrl::fromLocalFile(file)); };
    QCOMPARE(path(home), "~");
    QCOMPARE(path(home + "/project/"), "~/project");
    QCOMPARE(path(home + "x/project"), home + "x/project");
    QCOMPARE(path("/etc/ansible"), "/etc/ansible");
    // A desktop's dialog names the real folder where home is a link to it.
    QVERIFY(QDir().mkpath(home + "/project"));
    QVERIFY(QFile::link(home, home + "/link"));
    qputenv("HOME", (home + "/link").toUtf8());
    QCOMPARE(path(home + "/project"), "~/project");
    // And can reach it through another link, as macOS does its temporary folders.
    QVERIFY(QFile::link(home, home + "/alias"));
    QCOMPARE(path(home + "/alias/project"), "~/project");
  }

  void focusesAddAfterAddingOne() {
    writeFile(home_.path() + "/settings.json", R"({"theme": "dark", "fontSize": 20, "hosts": []})");
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.key(Qt::Key_Comma, kMod);
    QPointer window = app.window->findChild<QQuickWindow*>("settings");
    QVERIFY(QTest::qWaitForWindowActive(window));
    QMetaObject::invokeMethod(window, "open", QVariant("hosts"));
    QTest::keyClick(window, Qt::Key_Tab);
    QTest::keyClick(window, Qt::Key_Return);
    QTest::keyClick(window, Qt::Key_Down);
    QTest::keyClick(window, Qt::Key_Return);
    QTRY_COMPARE(app.settings.hostSources().size(), 1);
    // The menu has one kind fewer now, and the keys go back to its button.
    QTRY_COMPARE(window->activeFocusItem()->property("text").toString(), "Add…");
  }

  void hasMenusInTheWindow() {
#ifdef Q_OS_MACOS
    QSKIP("macOS has its own menu bar");
#endif
    App app;
    QTRY_VERIFY(app.atPrompt() && app.view->mapToScene({}).y() > 0);
    // Drawing a frame puts the menu titles in their places.
    app.window->grabWindow();
    const auto open = [&](int downs) {
      QTest::mouseClick(app.window, Qt::LeftButton, {}, {40, 20});
      QTest::qWait(100);
      app.shot("9-menu");
      for (int i = 0; i < downs; ++i) app.key(Qt::Key_Down);
      app.key(Qt::Key_Return);
      QTest::qWait(300);
    };
    open(1);
    QCOMPARE(app.workspace.projects()[0].sessions.size(), 2u);
    QTRY_VERIFY(app.atPrompt());
    app.type("x");
    QTRY_COMPARE(app.cursor(), 6);
    // Rename asks for a name, so the box must keep the focus as the menu closes.
    open(6);
    app.key(Qt::Key_A, Qt::ControlModifier);
    app.type("logs");
    app.key(Qt::Key_Return);
    QCOMPARE(app.workspace.current()->name(), "logs");
  }

  void hidesTheMenuBarUntilAltIsTapped() {
#ifdef Q_OS_MACOS
    QSKIP("macOS has its own menu bar");
#endif
    App app;
    QTRY_VERIFY(app.atPrompt());
    QPointer bar = app.window->findChild<QQuickItem*>("menuBar");
    QTRY_VERIFY(bar && bar->isVisible());
    const auto top = [&] { return app.view->mapToScene({}).y(); };
    const auto shown = top();
    Preferences(&app.settings, &app.workspace).set("show-menu-bar", false);
    QTRY_VERIFY(!bar->isVisible());
    QTRY_VERIFY(top() < shown);
    const auto hidden = top();
    const auto tap = [&](QWindow* window, Qt::KeyboardModifiers held = {}) {
      QTest::keyPress(window, Qt::Key_Alt, held);
      QTest::keyRelease(window, Qt::Key_Alt, held);
    };
    app.key(Qt::Key_B, Qt::AltModifier);
    tap(app.window, Qt::ControlModifier);
    // Alt that the window manager takes for a shortcut of its own.
    QTest::keyPress(app.window, Qt::Key_Alt);
    QEvent away(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(app.window, &away);
    QTest::keyRelease(app.window, Qt::Key_Alt);
    QTest::qWait(50);
    QVERIFY(!bar->isVisible());
    tap(app.window);
    QTRY_VERIFY(bar->isVisible());
    QVERIFY(bar->property("opened").toBool());
    // It goes over the terminal, which keeps its size.
    QCOMPARE(top(), hidden);
    app.key(Qt::Key_Escape);
    QTRY_VERIFY(!bar->isVisible());
    QTRY_VERIFY(app.view->hasActiveFocus());
    // Alt in another of Hord's windows is that window's.
    app.key(Qt::Key_Comma, kMod);
    QPointer settings = app.window->findChild<QQuickWindow*>("settings");
    QVERIFY(QTest::qWaitForWindowActive(settings));
    tap(settings);
    QTest::qWait(50);
    QVERIFY(!bar->isVisible());
    // A right click still has its menu while the bar is hidden.
    QMetaObject::invokeMethod(app.window, "popup", QVariant("status"), QVariant(-1), QVariant(QPointF(40, 40)));
    QTRY_VERIFY(bar->property("context").value<QObject*>() && bar->property("context").value<QObject*>()->property("visible").toBool());
  }

  void opensMenusOnTheProjectList() {
#ifdef Q_OS_MACOS
    QSKIP("macOS draws its own menus");
#endif
    App app;
    QTRY_VERIFY(app.atPrompt() && app.view->mapToScene({}).y() > 0);
    app.workspace.newProject("Web");
    app.window->grabWindow();
    auto* list = app.window->findChild<QQuickItem*>("projects");
    const auto unit = app.window->property("unit").toReal();
    const auto choose = [&](qreal row, int downs) {
      QTest::mouseClick(app.window, Qt::RightButton, {}, list->mapToScene({unit * 4, unit * (1.6 + 2 * row)}).toPoint());
      QTest::qWait(100);
      app.shot("10-context");
      for (int i = 0; i < downs; ++i) app.key(Qt::Key_Down);
      app.key(Qt::Key_Return);
      QTest::qWait(300);
    };
    // Rename the terminal in the project that is not open.
    choose(1, 1);
    app.key(Qt::Key_A, Qt::ControlModifier);
    app.type("logs");
    app.key(Qt::Key_Return);
    QCOMPARE(app.workspace.terminalName(1), "logs");
    QCOMPARE(app.workspace.projectName(), "Web");
    choose(0, 1);
    QCOMPARE(app.workspace.projectName(), "Home");
    QCOMPARE(app.workspace.projects()[0].sessions.size(), 2u);
  }

  void leavesUnusedShortcutsAlone() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    writeFile(home_.path() + "/bin/readkeys", R"sh(#!/bin/sh
printf "$1"
stty -icanon -echo min 1 time 0
echo ready
dd bs=64 count=1 2>/dev/null | od -An -tx1
stty min 0 time 5
dd bs=64 count=1 2>/dev/null | od -An -tx1
printf '\033[<u\033[>4m'
stty sane
)sh", true);
    const auto keys = [&](const QString& mode) {
      const auto command = app.terminal()->commandCount();
      const auto output = [&] { return QString::fromStdString(app.terminal()->output(command)).simplified(); };
      app.type("readkeys '" + mode + "'");
      app.key(Qt::Key_Return);
      if (!QTest::qWaitFor([&] { return app.terminal()->commandCount() > command && output() == "ready"; })) return "not ready: " + output();
      app.key(Qt::Key_E, kSuper);
      app.key(Qt::Key_A);
      if (!QTest::qWaitFor([&] { return app.atPrompt(); })) return "not finished: " + output();
      return output();
    };
    // A shell that asks for every modifier still gets only the letter.
    QCOMPARE(keys("\\033[>4;2m"), "ready 61");
    // A program that turned on the kitty protocol gets the shortcut too.
    QCOMPARE(keys("\\033[>1u"), "ready 1b 5b 31 30 31 3b 39 75 61");
  }

  void showsTheChosenCursor() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    const auto shape = [&] {
      GhosttyRenderState state = nullptr;
      ghostty_render_state_new(nullptr, &state);
      ghostty_render_state_update(state, app.terminal()->handle());
      GhosttyRenderStateCursor cursor{};
      cursor.size = sizeof cursor;
      ghostty_render_state_get(state, GHOSTTY_RENDER_STATE_DATA_CURSOR, &cursor);
      ghostty_render_state_free(state);
      return cursor.visual_style;
    };
    QCOMPARE(shape(), GHOSTTY_CURSOR_STYLE_BLOCK);
    app.settings.setCursor("bar");
    QCOMPARE(shape(), GHOSTTY_CURSOR_STYLE_BAR);
    // A program's own choice comes first, until it gives it up.
    app.run("printf '\\033[4 q'");
    QCOMPARE(shape(), GHOSTTY_CURSOR_STYLE_UNDERLINE);
    app.settings.setCursor("outline");
    QCOMPARE(shape(), GHOSTTY_CURSOR_STYLE_UNDERLINE);
    app.run("printf '\\033[0 q'");
    QCOMPARE(shape(), GHOSTTY_CURSOR_STYLE_BLOCK_HOLLOW);
  }

  void runsMacros() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    auto* clipboard = QGuiApplication::clipboard();
    const auto add = [&](const char* name, const char* command, const char* then) { QCOMPARE(app.settings.addMacro({name, command, then}), QString()); };
    const auto run = [&](const QString& name) { QMetaObject::invokeMethod(app.window, "run", QVariant("macro:" + name), QVariant(-1)); };
    add("Lines", "printf 'one\\ntwo\\n'", "copy");
    add("Secret", "echo hunter2", "secret");
    add("Locked", "echo hunter2 >&2; exit 3", "secret");
    add("Broken", "echo 'error: no such vault' >&2; exit 1", "copy");
    add("Word", "echo word", "type");
    add("Two lines", "printf 'echo a\\necho b'", "type");
    add("Here", "echo here", "here");
    add("Elsewhere", "sleep 5", "open");
    QVERIFY(!app.settings.addMacro({"Here", "ls", "copy"}).isEmpty());

    clipboard->clear();
    run("Lines");
    QTRY_COMPARE(clipboard->text(), "one\ntwo");
    QCOMPARE(app.message(), "Lines: 2 lines copied");
    run("Broken");
    QTRY_COMPARE(app.message(), "Broken: no such vault");
    QCOMPARE(clipboard->text(), "one\ntwo");

    run("Secret");
    QTRY_COMPARE(clipboard->text(), "hunter2");
    QCOMPARE(clipboard->mimeData()->data("x-kde-passwordManagerHint"), "secret");
    QCOMPARE(app.message(), "Secret copied for 45 seconds");
    run("Locked");
    QTRY_COMPARE(app.message(), "Locked failed with status 3");

    run("Word");
    QTRY_COMPARE(app.cursor(), 9);
    for (int i = 0; i < 4; ++i) app.key(Qt::Key_Backspace);
    QTRY_VERIFY(app.atPrompt());
    run("Two lines");
    QTRY_VERIFY(app.message().contains("nothing was typed"));
    QVERIFY(app.atPrompt());

    // Any shortcut can run a macro, and goes when the macro does.
    QCOMPARE(app.settings.setShortcut("macro:Here", Qt::Key_F5, Qt::NoModifier), QString());
    const auto before = app.terminal()->commandCount();
    app.key(Qt::Key_F5);
    QTRY_VERIFY(app.terminal()->commandCount() == before + 1 && app.atPrompt());
    QCOMPARE(app.terminal()->output(before, false), "here");
    app.settings.removeMacro(int(app.settings.macroNames().indexOf("Here")));
    QVERIFY(app.settings.keymap().sequences("macro:Here").isEmpty());

    run("Elsewhere");
    QCOMPARE(app.workspace.current()->name(), "Elsewhere");
    app.workspace.closeTerminal();
  }

  void showsPartsInTheStatusBar() {
    const auto project = QFileInfo(home_.path()).canonicalFilePath() + "/project";
    QDir().mkpath(project + "/.git/worktrees/other");
    QDir().mkpath(project + "/source");
    QDir().mkpath(home_.path() + "/other");
    writeFile(project + "/.git/HEAD", "ref: refs/heads/feature/bar\n");
    writeFile(project + "/.git/worktrees/other/HEAD", "0123456789abcdef\n");
    writeFile(home_.path() + "/other/.git", "gitdir: ../project/.git/worktrees/other\n");
    QCOMPARE(Parts::branchOf(project + "/source"), "feature/bar");
    QCOMPARE(Parts::branchOf(home_.path() + "/other"), "0123456");
    QCOMPARE(Parts::branchOf("/"), "");

    App app;
    QTRY_VERIFY(app.atPrompt());
    auto* parts = app.window->findChild<Parts*>();
    auto* bar = app.window->findChild<QQuickItem*>("status");
    const auto text = [&](const QString& id) { return parts->values().value(parts->ids().indexOf(id)).toMap()["text"].toString(); };
    QCOMPARE(parts->ids(), QStringList({"terminal", "branch", "space", "hints", "time"}));
    QVERIFY(!text("time").isEmpty());
    QCOMPARE(text("branch"), "");
    app.run("cd project/source");
    QTRY_COMPARE(text("branch"), "feature/bar");

    // A command starts again in each folder, and only its first line shows.
    QCOMPARE(app.settings.addStatusPart({"command", "Here", "basename \"$PWD\"; echo more; echo wrong >&2"}), QString());
    QVERIFY(!app.settings.addStatusPart({"command", "", "date"}).isEmpty());
    app.settings.addStatusPart({"folder"});
    QTRY_COMPARE(text("command"), "source");
    QCOMPARE(text("folder"), "~/project/source");
    app.run("cd ..");
    QTRY_COMPARE(text("command"), "project");
    app.settings.moveStatusPart(5, 0);
    QCOMPARE(parts->ids().first(), "command");
    QCOMPARE(text("command"), "project");
    app.settings.removeStatusPart(0);
    QVERIFY(!parts->ids().contains("command"));

    // Hiding it leaves its room to the terminal, but messages still show.
    const auto before = app.view->height();
    app.run("true");
    QMetaObject::invokeMethod(app.window, "run", QVariant("toggle-status-bar"), QVariant(-1));
    QTRY_VERIFY(!bar->isVisible());
    QCOMPARE(app.view->height(), before + bar->height());
    QVERIFY(parts->ids().isEmpty());
    app.key(Qt::Key_Up, kMod);
    QTRY_VERIFY(bar->isVisible() && bar->width() < app.window->width() / 2);
    app.key(Qt::Key_Escape);
    QTRY_VERIFY(!bar->isVisible());
  }

  void takesSecretsAway() {
    auto* clipboard = QGuiApplication::clipboard();
    SecretClipboard secrets;
    QSignalSpy cleared(&secrets, &SecretClipboard::cleared);
    secrets.copy("hunter2", 20);
    QCOMPARE(clipboard->text(), "hunter2");
    QTRY_COMPARE(cleared.size(), 1);
    QCOMPARE(clipboard->text(), QString());
    secrets.copy("hunter2", 20);
    clipboard->setText("something else");
    QTest::qWait(60);
    QCOMPARE(clipboard->text(), "something else");
    QCOMPARE(cleared.size(), 1);
  }

  void hasReadableThemes() {
    QVERIFY(Theme::all().size() > 1000);
    for (const auto& theme : Theme::all()) {
      const auto colour = [&](const char* name) { return theme.window[name].value<QColor>(); };
      // A few borrowed grounds are too close to the middle for any text to
      // reach the usual contrast. What is written there gets the best there is.
      const auto best = std::max(Theme::contrast(Qt::white, colour("ground")), Theme::contrast(Qt::black, colour("ground")));
      for (const char* ground : {"ground", "panel", "raised"}) {
        QVERIFY2(Theme::contrast(colour("text"), colour(ground)) >= (ground == QString("ground") ? std::min(best, 7.0) : 7), qPrintable(theme.name + " text on " + ground));
        QVERIFY2(Theme::contrast(colour("soft"), colour(ground)) >= 4.5, qPrintable(theme.name + " soft on " + ground));
      }
      for (const auto& project : theme.projects) {
        QVERIFY2(Theme::contrast(project.value<QColor>(), colour("onProject")) >= 4.5, qPrintable(theme.name + " project"));
      }
    }
  }

  void choosesThemes() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    for (const char* list : {"hosts", "font", "theme", "dark-theme", "light-theme", "keymap", "keep-running", "project-colour"}) {
      QMetaObject::invokeMethod(app.window, "run", QVariant(list), QVariant(-1));
      QTRY_VERIFY(app.switcher.rowCount() > 0);
      app.key(Qt::Key_Escape);
    }
    const auto open = [&](const QString& name) {
      QMetaObject::invokeMethod(app.window, "run", QVariant("theme"), QVariant(-1));
      app.type(name);
    };
    open("solarized light");
    QCOMPARE(app.settings.colourTheme().name, "Solarized Light");
    QVERIFY(!app.settings.dark());
    app.key(Qt::Key_Escape);
    QCOMPARE(app.settings.colourTheme().name, "Hord Dark");
    open("solarized light");
    app.key(Qt::Key_Return);
    QCOMPARE(app.settings.theme(), "light");
    QCOMPARE(app.settings.lightTheme(), "Solarized Light");
    open("nord");
    app.key(Qt::Key_Return);
    QCOMPARE(app.settings.theme(), "dark");
    QCOMPARE(app.settings.colourTheme().name, "Nord");
    QCOMPARE(app.terminal()->commandCount(), 0u);
  }

  void changesShortcuts() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.key(Qt::Key_Question, kMod | Qt::ShiftModifier);
    auto* window = app.window->findChild<QQuickWindow*>("settings");
    QVERIFY(QTest::qWaitForWindowActive(window));
    for (const QChar c : QString("new terminal")) QTest::keyClick(window, c.toLatin1());
    QTest::keyClick(window, Qt::Key_Return);
    // Typing a letter must stay possible.
    QTest::keyClick(window, Qt::Key_X);
    QCOMPARE(app.settings.keymap().sequences("new-shell").size(), 1);
    const auto before = app.settings.keymap().shortcut("new-shell");
    QTest::keyClick(window, Qt::Key_J, kMod);
    QVERIFY(app.settings.keymap().shortcut("new-shell").endsWith("J"));
    QCOMPARE(app.settings.keymap().shortcut("commands"), "");
    app.settings.resetShortcut("new-shell");
    QCOMPARE(app.settings.keymap().shortcut("new-shell"), before);
    QVERIFY(!app.settings.keymap().shortcut("commands").isEmpty());

    app.settings.removeShortcut("new-shell");
    QCOMPARE(app.settings.keymap().shortcut("new-shell"), "");
    app.settings.resetShortcut("new-shell");
    QCOMPARE(app.settings.keymap().shortcut("new-shell"), before);
    // Every shortcut can be written down and read back.
    for (const auto& entry : Keymap::actions()) {
      for (const auto& keys : app.settings.keymap().sequences(entry.id)) {
#ifdef Q_OS_MACOS
        QCOMPARE(Keymap::parse(Keymap::text(keys), true), keys);
#else
        QCOMPARE(Keymap::parse(Keymap::text(keys), false), keys);
#endif
      }
    }
  }

  void drawsImages() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    writeFile(home_.path() + "/red", QByteArray("\xff\0\0", 3));
    writeFile(home_.path() + "/bin/show",
              R"sh(#!/bin/sh
printf '\033_Ga=T,f=24,s=1,v=1,c=6,r=3,t=f;%s\033\\\n' "$(printf %s "$HOME/red" | base64 | tr -d '\n')"
)sh", true);
    app.run("show");
    QTRY_VERIFY([&] {
      const auto picture = app.window->grabWindow();
      int red = 0;
      for (int y = 0; y < picture.height(); y += 4)
        for (int x = 0; x < picture.width(); x += 4) red += picture.pixelColor(x, y) == QColor(255, 0, 0);
      return red > 50;
    }());
  }

  void restartsEndedTerminals() {
    App app;
    QTRY_VERIFY(app.atPrompt());
    app.type("exit");
    app.key(Qt::Key_Return);
    QTRY_COMPARE(app.workspace.current()->state(), "Ended");
    app.key(Qt::Key_Return);
    QTRY_VERIFY(app.workspace.current()->state().isEmpty() && app.atPrompt());
  }

  // Draws the scenes in design/window.html, for comparison and for the guide.
  void drawsTheDesign() {
    if (!qEnvironmentVariableIsSet("HORD_SHOTS")) QSKIP("HORD_SHOTS is not set");
    const auto bin = home_.path() + "/bin/";
    writeFile(bin + "ssh", "#!/bin/bash\nexport PS1='\\[\\e[32m\\]root@web1\\[\\e[0m\\]:\\[\\e[34m\\]~\\[\\e[0m\\]# '; exec bash --norc --noprofile\n", true);
    writeFile(bin + "uptime", "#!/bin/sh\necho ' 09:14:02 up 41 days,  load average: 0.31'\n", true);
    writeFile(bin + "systemctl", "#!/bin/sh\necho active\n", true);
    for (const auto* tool : {"opencode", "copilot", "cursor-agent"}) writeFile(bin + tool, "#!/bin/sh\nread -r line\n", true);
    writeFile(bin + "journalctl",
              "#!/bin/sh\nprintf '09:02:11 nginx[812]: \\033[33mupstream timed out\\033[0m\\n09:02:11 nginx[812]: \\033[31m502 GET /api/health"
              "\\033[0m\\n09:03:40 nginx[812]: signal process started\\n09:03:41 systemd[1]: Reloaded nginx.service\\n09:12:55 nginx[812]: 200 GET "
              "/api/health\\n'\n", true);
    writeFile(bin + "claude",
              "#!/bin/sh\nprintf '\\033[35m>\\033[0m fix the failing import test\\n\\n\\033[33m●\\033[0m The date parser drops the time zone.\\n"
              "  I will correct it and run the tests.\\n\\n\\033[33m●\\033[0m Edit \\033[34mimporter/dates.py\\033[0m\\n"
              "  \\033[31m- return parse(value)\\033[0m\\n  \\033[32m+ return parse(value, tz=UTC)\\033[0m\\n\\n"
              "\\033[33m●\\033[0m Run \\033[34mpytest tests/test_import.py\\033[0m?\\n  \\033[1m1. Yes\\033[0m   2. No\\n\\n\\033[35m>\\033[0m '\n"
              "sleep 1; printf '\\a'; read -r line\n", true);
    QDir().mkpath(home_.path() + "/.ssh");
    writeFile(home_.path() + "/.ssh/config", "Host staging-web\n");
    writeFile(home_.path() + "/settings.json",
              R"({"theme": "dark", "fontSize": 32, "font": "Hack Nerd Font", "showProjects": true, "ansible": ["~"]})");
    App app;
    app.window->resize(1400, 860);
    auto& work = app.workspace;
    const auto named = [&](const QString& name) { work.rename(name); };
    work.renameProject("Web servers");
    work.closeTerminal();
    for (const QString host : {"web1", "web2"}) work.openHost({host, {}, host});
    work.newShell();
    named("playbooks");
    work.newProject("Label site");
    work.closeTerminal();
    work.openTool({"importer", "claude", "claude"});
    work.openTool({"artwork", "codex", "sleep 100"});
    work.newShell();
    named("server");
    work.newProject("Home");
    named("notes");
    work.select(1, 0);
    QTest::qWait(300);
    work.select(0, 0);
    QTRY_VERIFY(app.terminal() && app.cursor() > 5);
    for (const QString command : {"uptime", "journalctl -u nginx -n 5", "systemctl is-active nginx"}) {
      const auto before = app.terminal()->commandCount();
      app.type(command);
      app.key(Qt::Key_Return);
      QTRY_VERIFY(app.terminal()->commandCount() == before + 1 && !app.terminal()->busy());
    }
    QTRY_COMPARE(work.projects()[1].sessions[0]->state(), "Waiting");
    for (const QString theme : {"dark", "light"}) {
      app.settings.setTheme(theme);
      app.settings.setShowProjects(true);
      work.select(0, 0);
      app.view->showCommand(1);
      app.key(Qt::Key_C, kMod);
      app.shot("1-command-" + theme);
      app.key(Qt::Key_Escape);
      app.key(Qt::Key_F, kMod);
      app.type("nginx");
      app.shot("18-find-" + theme);
      app.key(Qt::Key_Escape);
      app.key(Qt::Key_K, kMod);
      app.type("web");
      app.shot("2-search-" + theme);
      app.key(Qt::Key_Escape);
      app.settings.setNewestFirst(true);
      app.view->showCommand(1);
      app.shot("17-newest-" + theme);
      app.settings.setNewestFirst(false);
      app.view->showCommand(1);
      app.settings.setShowProjects(false);
      app.key(Qt::Key_J, kMod);
      app.shot("3-commands-" + theme);
      app.key(Qt::Key_Escape);
      work.select(1, 0);
      app.shot("4-tool-" + theme);
    }
    for (const int size : {14, 56}) {
      app.settings.setFontSize(size);
      app.settings.setShowProjects(true);
      work.select(0, 0);
      app.view->showCommand(1);
      app.shot(QString("5-size-%1").arg(size));
      app.key(Qt::Key_K, kMod);
      app.shot(QString("6-search-size-%1").arg(size));
      app.key(Qt::Key_Escape);
    }
    const auto open = [&](const char* name, const char* action) {
      QMetaObject::invokeMethod(app.window, "run", QVariant(action), QVariant(-1));
      return app.window->findChild<QQuickWindow*>(name);
    };
    app.settings.addHostSource({"known-hosts", {}, {}, {}});
    app.settings.setHostMarked("Ansible · webservers", true);
    app.settings.addMacro({"Bank password", "pass show bank", "secret"});
    app.settings.addMacro({"Today's date", "date +%F", "type"});
    app.settings.addMacro({"Restart nginx", "sudo systemctl restart nginx", "here"});
    app.settings.setRedact(true);
    app.settings.setRedactWith("model");
    for (const auto& [theme, size] : {std::pair<QString, int>{"dark", 14}, {"light", 32}}) {
      app.settings.setTheme(theme);
      app.settings.setFontSize(size);
      auto* settings = open("settings", "settings");
      for (const auto& page : settings->property("preferences").value<Preferences*>()->all()) {
        QStringList places;
        for (const auto& tab : page.tabs) places.append(tab.value);
        if (places.isEmpty()) places.append(page.id);
        for (const auto& place : places) {
          QMetaObject::invokeMethod(settings, "open", QVariant(place));
          QTest::qWait(50);
          settings->grabWindow().save(qEnvironmentVariable("HORD_SHOTS") + QString("/7-settings-%1-%2.png").arg(place, theme));
        }
      }
      settings->close();
      auto* guide = open("guide", "guide");
      QTest::qWait(50);
      guide->grabWindow().save(qEnvironmentVariable("HORD_SHOTS") + "/8-guide-" + theme + ".png");
      guide->close();
      auto* about = open("about", "about");
      QTest::qWait(50);
      about->grabWindow().save(qEnvironmentVariable("HORD_SHOTS") + "/12-about-" + theme + ".png");
      about->close();
      app.key(Qt::Key_Escape);
      app.shot("9-window-" + theme);
    }
    writeFile(home_.path() + "/.git", "gitdir: git\n");
    QDir().mkpath(home_.path() + "/git");
    writeFile(home_.path() + "/git/HEAD", "ref: refs/heads/rolling-restart\n");
    app.settings.addStatusPart({"folder"});
    app.settings.addStatusPart({"command", "Battery", "echo 87%"});
    app.settings.moveStatusPart(5, 2);
    work.select(0, 2);
    QTest::qWait(700);
    for (const auto& [theme, size] : {std::pair<QString, int>{"dark", 14}, {"light", 32}}) {
      app.settings.setTheme(theme);
      app.settings.setFontSize(size);
      QTest::qWait(100);
      app.shot("16-status-" + theme);
      work.current()->send("uptime\r");
      QTRY_VERIFY(app.terminal()->commandCount() > 0 && !app.terminal()->busy());
      app.view->showCommand(0);
      app.key(Qt::Key_C, kMod);
      app.shot("16-status-noting-" + theme);
      app.settings.setShowStatusBar(false);
      app.shot("16-status-hidden-" + theme);
      app.settings.setShowStatusBar(true);
      app.key(Qt::Key_Escape);
      QTest::qWait(700);
    }
    app.settings.setTheme("dark");
    for (const int size : {14, 34}) {
      app.settings.setFontSize(size);
      app.settings.setCompactProjects(true);
      app.view->showCommand(1);
      app.shot(QString("11-compact-%1").arg(size));
      app.settings.setCompactProjects(false);
      app.settings.chooseTheme("Kanagawa Wave");
      QMetaObject::invokeMethod(app.window, "run", QVariant("theme"), QVariant(-1));
      app.shot(QString("13-themes-%1").arg(size));
      app.key(Qt::Key_Escape);
      app.settings.chooseTheme("Hord Dark");
    }
    for (const QString name : {"Catppuccin Mocha", "Gruvbox Light"}) {
      app.settings.setFontSize(14);
      app.settings.chooseTheme(name);
      app.view->showCommand(1);
      app.shot("14-" + name.toLower().replace(' ', '-'));
    }
  }

  void keepsBrokenSettings() {
    App app;
    const QByteArray broken = R"({"theme": "dark", )";
    writeFile(app.settings.path(), broken);
    app.settings.load();
    app.settings.setFontSize(40);
    QFile file(app.settings.path());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), broken);
  }

  void keymapsAreValid() {
    for (const auto& set : Keymap::sets()) {
      Keymap keymap;
      keymap.load(set, {});
      QCOMPARE(keymap.problems().join("; "), QString());
      QVERIFY(!keymap.shortcut("copy").isEmpty());
    }
    Keymap keymap;
    keymap.load("standard", QJsonObject{{"terminal", QJsonObject{{"Mod+K", QJsonValue()}, {"Mod+P", "search"}, {"Mod+Nope", "copy"}, {"F1", "fly"}}}});
    QCOMPARE(keymap.problems().size(), 2);
    QVERIFY(keymap.shortcut("search").endsWith("P"));
  }

  void readsHosts() {
    const auto ssh = home_.path() + "/.ssh";
    QDir().mkpath(ssh + "/conf.d");
    writeFile(ssh + "/config", "Include conf.d/*\nHost one two # note\nhost=three\nHost * !four *.five\nHost -oProxyCommand=x $(six)\n");
    writeFile(ssh + "/conf.d/extra", "Host included\n");
    QStringList names;
    for (const auto& host : hosts::fromSshConfig(ssh + "/config", ssh)) names.append(host.name);
    QCOMPARE(names.join(' '), "included one two three");

    writeFile(ssh + "/known_hosts", "|1|hash= ssh-ed25519 A\n[git.example.com]:2222,192.0.2.1 ssh-ed25519 A\nweb.example.com ssh-rsa A\n");
    const auto known = hosts::fromKnownHosts(ssh + "/known_hosts");
    QCOMPARE(known.size(), 2);
    QCOMPARE(known[0].command, "-p 2222 git.example.com");

    const auto ansible = hosts::fromAnsible(R"json({"_meta": {"hostvars": {
      "web1": {"ansible_host": "192.0.2.5", "ansible_port": 2222, "ansible_user": "deploy"},
      "bad": {"ansible_host": "$(reboot)"}, "here": {"ansible_connection": "local"}}},
      "all": {"children": ["ungrouped", "live"]}, "live": {"children": ["web"]}, "web": {"hosts": ["web1", "web2", "bad", "here"]}})json");
    QCOMPARE(ansible.size(), 2);
    QCOMPARE(ansible[0], (RemoteHost{"web1", "Ansible · web", "-p 2222 -l deploy 192.0.2.5", {"Ansible · web", "Ansible · live"}}));
    QCOMPARE(ansible[1].command, "web2");
    const auto merged = hosts::merge({ansible, {{"web1", "SSH config", "web1", {"SSH config"}}}});
    QCOMPARE(merged.size(), 2);
    QCOMPARE(merged[0].groups, QStringList({"Ansible · web", "Ansible · live", "SSH config"}));

    const auto commands = [](const QList<RemoteHost>& list) {
      QStringList result;
      for (const auto& host : list) result.append(host.name + "=" + host.command);
      return result.join(' ');
    };
    QCOMPARE(commands(hosts::fromTerraform(R"json({"version": 4, "resources": [
      {"mode": "managed", "type": "hcloud_server", "name": "web", "instances": [{"attributes": {"name": "web1", "ipv4_address": "192.0.2.10"}}]},
      {"mode": "managed", "type": "aws_instance", "name": "db", "instances": [{"index_key": 1, "attributes": {"public_ip": "", "private_ip": "10.0.0.4", "tags": null}}]},
      {"mode": "managed", "type": "google_compute_instance", "name": "g", "instances": [{"attributes": {"name": "gce",
        "network_interface": [{"network_ip": "10.0.0.5", "access_config": [{"nat_ip": "192.0.2.12"}]}]}}]},
      {"mode": "managed", "type": "proxmox_virtual_environment_vm", "name": "p", "instances": [{"attributes": {"name": "vm", "ipv4_addresses": [["127.0.0.1"], ["192.0.2.13"]]}}]},
      {"mode": "managed", "type": "ansible_host", "name": "a", "instances": [{"attributes": {"name": "edge", "groups": ["front"], "variables": {"ansible_host": "edge.example.com", "ansible_user": "ops"}}}]},
      {"mode": "data", "type": "hcloud_server", "name": "x", "instances": [{"attributes": {"name": "other", "ipv4_address": "192.0.2.99"}}]},
      {"mode": "managed", "type": "aws_db_instance", "name": "x", "instances": [{"attributes": {"name": "db", "address": "db.example.com", "password": "secret"}}]}]})json")),
             "web1=192.0.2.10 db-1=10.0.0.4 gce=192.0.2.12 vm=192.0.2.13 edge=-l ops edge.example.com");

    const auto tailscale = hosts::fromTailscale(R"json({"BackendState": "Running", "CurrentTailnet": {"MagicDNSEnabled": true}, "Peer": {
      "a": {"HostName": "Web 1", "DNSName": "web1.tail1234.ts.net.", "OS": "linux", "Tags": ["tag:web"], "TailscaleIPs": ["100.64.0.2"]},
      "b": {"HostName": "phone", "DNSName": "phone.tail1234.ts.net.", "OS": "iOS", "TailscaleIPs": ["100.64.0.3"]}}})json");
    QCOMPARE(tailscale->size(), 1);
    QCOMPARE(tailscale->at(0), (RemoteHost{"web1", "Tailscale · web", "web1.tail1234.ts.net", {"Tailscale · web"}}));
    QVERIFY(!hosts::fromTailscale(R"({"BackendState": "NeedsLogin"})"));
    QCOMPARE(commands(*hosts::fromNetBird(R"json({"peers": {"details": [{"fqdn": "nas.netbird.cloud", "netbirdIp": "100.90.0.2"}, {"fqdn": "", "netbirdIp": "100.90.0.3/16"}]}})json")),
             "nas=nas.netbird.cloud 100.90.0.3=100.90.0.3");
    QVERIFY(!hosts::fromNetBird("Daemon status: NeedsLogin\n"));
    const auto coder = hosts::fromCoder(R"json([{"name": "dev", "owner_name": "ada"}, {"name": "$(x)", "owner_name": "ada"}])json");
    QCOMPARE(coder.size(), 1);
    QVERIFY(coder[0].command.startsWith("-o ProxyCommand=\"coder ssh --stdio ada/dev\" ") && coder[0].command.endsWith(" coder.dev"));
    QCOMPARE(commands(hosts::fromCommand("# mine\nops@web1.example.com:2222 Front door\n\nweb2.example.com\n-oProxyCommand=x\n")),
             "Front door=-p 2222 -l ops web1.example.com web2.example.com=web2.example.com");
  }

  void saysWhyHostsCannotBeRead() {
    const auto ssh = home_.path() + "/.ssh";
    QDir().mkpath(ssh);
    writeFile(ssh + "/config", "Host one\n");
    writeFile(home_.path() + "/terraform.tfstate", R"({"resources": [{"mode": "managed", "type": "hcloud_server", "name": "w", "instances": [{"attributes": {"name": "w", "ipv4_address": "192.0.2.1"}}]}]})");
    HostList list;
    list.refresh({{"ssh-config", {}, {}, {}},
                  {"ansible", "~/gone", {}, {}},
                  {"terraform", "~/terraform.tfstate", {}, {}},
                  {"command", {}, "Mine", "printf 'web1.example.com\nweb2.example.com\n'"},
                  {"command", {}, "Broken", "printf '\\033[31m│\\033[0m Error: Token expired\\n│\\n│ Please sign in.\\n' >&2; exit 3"},
                  {"command", {}, "Missing", "exec no-such-program"}});
    QTRY_COMPARE(list.status(), QStringList({"1 host", "Not found", "1 host", "2 hosts", "Token expired", "Not installed"}));
    QCOMPARE(list.all().size(), 4);
    QCOMPARE(list.all()[1].groups, QStringList("Terraform ~/terraform.tfstate"));
    list.refresh({});
    QVERIFY(list.all().isEmpty());
  }

  void readsAnsibleThroughDirenv() {
    const auto bin = home_.path() + "/bin/";
    const auto project = home_.path() + "/project";
    QFile::remove(bin + "ansible-inventory");
    QDir().mkpath(project + "/.venv/bin");
    writeFile(project + "/ansible.cfg", {});
    writeFile(project + "/.envrc", "source .venv/bin/activate\n");
    writeFile(project + "/.venv/bin/ansible-inventory",
              R"(#!/bin/sh
echo '{"_meta": {"hostvars": {}}, "web": {"hosts": ["web1.example.com", "web2.example.com"]}}'
)", true);
    writeFile(bin + "direnv", "#!/bin/sh\n[ \"$1\" = exec ] || exit 2\necho 'direnv: loading .envrc' >&2\ncd \"$2\" && shift 2 && PATH=\"$PWD/.venv/bin:$PATH\" exec \"$@\"\n", true);
    const auto empty = home_.path() + "/empty";
    QDir().mkpath(empty + "/.venv/bin");
    writeFile(empty + "/ansible.cfg", {});
    writeFile(empty + "/.envrc", "source .venv/bin/activate\n");
    writeFile(empty + "/.venv/bin/ansible-inventory", "#!/bin/sh\necho '{\"_meta\": {\"hostvars\": {}}}'\n", true);
    QDir().mkpath(home_.path() + "/plain");
    QFile::copy(project + "/ansible.cfg", home_.path() + "/plain/ansible.cfg");
    HostList list;
    list.refresh({{"ansible", "~/project", {}, {}}, {"ansible", "~/empty", {}, {}}, {"ansible", "~/plain", {}, {}}});
    // What direnv says as it loads is no complaint, and a folder without an .envrc is read as before.
    QTRY_COMPARE(list.status(), QStringList({"2 hosts", "0 hosts", "Not installed"}));
  }
};

int main(int argc, char** argv) {
  hord::installPngDecoder();
  // A platform theme could otherwise put a real desktop dialog on screen.
  QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
  QGuiApplication app(argc, argv);
  WindowTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "window_test.moc"
