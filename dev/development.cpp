#include "development.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDirIterator>
#include <QKeyEvent>
#include <QQmlAbstractUrlInterceptor>
#include <QRegularExpression>
#include <QThread>

namespace {

constexpr int kLookEvery = 400;
const QString kSource = HORD_SOURCE;
const QString kQml = kSource + "/src/app/qml/";

QString problem;

// Reads the window from the source rather than the copy inside the program.
class FromSource : public QQmlAbstractUrlInterceptor {
  QUrl intercept(const QUrl& url, DataType) override {
    static const QString inside = "/qt/qml/Hord/src/app/qml/";
    return url.scheme() == "qrc" && url.path().startsWith(inside) ? QUrl::fromLocalFile(kQml + url.path().mid(inside.size())) : url;
  }
} fromSource;

void keepProblem(QtMsgType type, const QMessageLogContext&, const QString& text) {
  // A file that cannot be read makes every file that uses it "unavailable".
  if (type != QtDebugMsg && type != QtInfoMsg && problem.isEmpty() && text.contains(".qml:") && !text.endsWith("unavailable")) problem = text;
  std::fprintf(stderr, "%s\n", qPrintable(text));
}

bool isLive(const QString& path) { return path.startsWith(kQml); }

size_t stamp(bool live) {
  size_t result = 0;
  for (const auto& folder : {QStringLiteral("/src"), QStringLiteral("/dev"), QStringLiteral("/docs")}) {
    for (QDirIterator it(kSource + folder, QDir::Files, QDirIterator::Subdirectories); it.hasNext();) {
      const auto file = it.nextFileInfo();
      if (isLive(file.filePath()) == live) result ^= qHashMulti(0, file.filePath(), file.lastModified().toMSecsSinceEpoch());
    }
  }
  if (!live) result ^= qHash(QFileInfo(kSource + "/CMakeLists.txt").lastModified().toMSecsSinceEpoch());
  return result;
}

}  // namespace

Development::Development(Settings& settings, Workspace& workspace, Switcher& switcher)
    : settings_(settings), workspace_(workspace), switcher_(switcher), live_(stamp(true)), compiled_(stamp(false)) {
  qInstallMessageHandler(keepProblem);
  qApp->installEventFilter(this);
  connect(&poll_, &QTimer::timeout, this, &Development::look);
  poll_.start(kLookEvery);
  builder_.setProcessChannelMode(QProcess::MergedChannels);
  connect(&builder_, &QProcess::finished, this, [this](int code) {
    const auto output = QString::fromUtf8(builder_.readAll());
    if (compiled_ != stamp(false)) return build();
    if (code == 0) return say(tr("New build ready: %1 to use it").arg(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_U).toString(QKeySequence::NativeText)));
    static const QRegularExpression error("^(?:.*/)?([^/\n]+:\\d+(?::\\d+)?: (?:fatal )?error: .*)$", QRegularExpression::MultilineOption);
    const auto found = error.match(output);
    std::fprintf(stderr, "%s\n", qPrintable(output));
    say(tr("Build failed: %1").arg(found.hasMatch() ? found.captured(1) : tr("see the log")));
  });
}

Development::~Development() {
  qInstallMessageHandler(nullptr);
  builder_.disconnect();
  builder_.kill();
  builder_.waitForFinished(1000);
}

Development::Shown Development::load(const QVariantMap& properties) {
  Shown next{std::make_unique<QQmlEngine>(), nullptr};
  next.engine->addUrlInterceptor(&fromSource);
  connect(next.engine.get(), &QQmlEngine::quit, qApp, &QCoreApplication::quit, Qt::QueuedConnection);
  problem.clear();
  next.window = openWindow(*next.engine, settings_, workspace_, switcher_, properties);
  return next;
}

bool Development::open(const QVariantMap& properties) {
  shown_ = load(properties);
  return shown_.window != nullptr;
}

void Development::look() {
  if (reloading_) return;
  if (const auto now = stamp(true); now != live_) {
    live_ = now;
    reload();
  }
  if (const auto now = stamp(false); now != compiled_ && builder_.state() == QProcess::NotRunning) build();
}

void Development::reload() {
  reloading_ = true;
  const auto place = shown_.window->geometry();
  auto next = load({{"x", place.x()}, {"y", place.y()}, {"width", place.width()}, {"height", place.height()}});
  if (next.window) {
    // The old window goes before the engine it belongs to.
    shown_.window.reset();
    shown_ = std::move(next);
  }
  if (!problem.isEmpty()) say(problem.section('/', -1));
  reloading_ = false;
}

void Development::build() {
  compiled_ = stamp(false);
  say(tr("Building"));
  builder_.start(HORD_CMAKE, {"--build", HORD_BUILD, "--target", "hord-dev", "-j", QString::number(QThread::idealThreadCount())});
}

void Development::restart() {
  workspace_.leaveRunning();
  const auto place = shown_.window->geometry();
  QProcess::startDetached(QCoreApplication::applicationFilePath(),
                          {QString("%1,%2,%3,%4").arg(place.x()).arg(place.y()).arg(place.width()).arg(place.height())});
  QCoreApplication::quit();
}

bool Development::eventFilter(QObject* object, QEvent* event) {
  if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
    auto* key = static_cast<QKeyEvent*>(event);
    if (key->key() == Qt::Key_U && key->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier)) {
      key->accept();
      if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) QTimer::singleShot(0, this, &Development::restart);
      return true;
    }
  }
  return QObject::eventFilter(object, event);
}
