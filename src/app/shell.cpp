#include "app/shell.h"

#include <pwd.h>
#include <signal.h>
#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>

namespace {

QByteArray script(const QString& name) {
  QFile file(":/shell/" + name);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool keep(const QString& path, const QByteArray& text) {
  QFile now(path);
  if (now.open(QIODevice::ReadOnly) && now.readAll() == text) return true;
  QSaveFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(text) == text.size() && file.commit();
}

// What went wrong: the first error, or else the first warning, or else the last
// thing the program said.
QString complaint(const QByteArray& errors) {
  static const QRegularExpression colour("\x1b\\[[0-9;]*m"), box("\\A[│╷╵ ]+"), labelled("\\A\\[?(error|fatal|warning)\\]?: *(.+)", QRegularExpression::CaseInsensitiveOption);
  QString error, warning, last;
  for (const auto& line : QString::fromUtf8(errors).remove(colour).split('\n')) {
    const auto text = line.simplified().remove(box);
    if (text.isEmpty() || text.contains("job control") || text.contains("terminal process group")) continue;
    // direnv says what it loads on every run; only its errors matter.
    if (text.startsWith("direnv: ") && !text.startsWith("direnv: error")) continue;
    last = text;
    const auto match = labelled.match(text);
    auto& kind = match.captured(1).toLower() == "warning" ? warning : error;
    if (match.hasMatch() && kind.isEmpty()) kind = match.captured(2);
  }
  const auto result = !error.isEmpty() ? error : !warning.isEmpty() ? warning : last;
  return result.size() > 160 ? result.left(159) + "…" : result;
}

}  // namespace

QString userShell() {
  if (const auto shell = qEnvironmentVariable("SHELL"); !shell.isEmpty()) return shell;
  if (const auto* user = getpwuid(getuid()); user && user->pw_shell && *user->pw_shell) return QFile::decodeName(user->pw_shell);
  return "/bin/sh";
}

QStringList markedShell(const QString& directory, QProcessEnvironment& environment) {
  const auto shell = userShell();
  const auto name = QFileInfo(shell).fileName();
  const auto file = [&](const QString& path) { return directory + "/" + path; };
  if (name == "bash" && QDir().mkpath(directory) && keep(file("hord.bash"), script("hord.bash"))) {
    return {shell, "--init-file", file("hord.bash"), "-i"};
  }
  if (name == "zsh" && QDir().mkpath(file("zsh")) && keep(file("zsh/.zshenv"), script("zshenv"))) {
    if (environment.contains("ZDOTDIR")) environment.insert("HORD_ZDOTDIR", environment.value("ZDOTDIR"));
    environment.insert("ZDOTDIR", file("zsh"));
  }
  if (name == "fish") return {shell, "-l", "-C", QString::fromUtf8(script("hord.fish"))};
  return {shell, "-l"};
}

QString markedRemoteShell() {
  QByteArray text = R"sh(case ${SHELL##*/} in
bash) exec "$SHELL" --init-file /dev/fd/3 -i 3<<'HORD_END'
BASH_SCRIPT
exec 3<&-
HORD_END
;;
zsh) if d=$(mktemp -d "${TMPDIR:-/tmp}/hord.XXXXXX"); then
cat > "$d/.zshenv" <<'HORD_END'
command rm -f -- "$ZDOTDIR/.zshenv"; command rmdir -- "$ZDOTDIR"
ZSH_SCRIPT
HORD_END
if [ "${ZDOTDIR+set}" ]; then export HORD_ZDOTDIR="$ZDOTDIR"; fi
export ZDOTDIR="$d"
fi ;;
fish) exec "$SHELL" -l -C "$(cat <<'HORD_END'
FISH_SCRIPT
HORD_END
)" ;;
esac
exec "${SHELL:-sh}" -l
)sh";
  static const QRegularExpression comments("^ *(#.*)?\n", QRegularExpression::MultilineOption);
  const auto brief = [](const QString& name) { return QString::fromUtf8(script(name)).remove(comments).trimmed().toUtf8(); };
  text.replace("BASH_SCRIPT", brief("hord.bash")).replace("ZSH_SCRIPT", brief("zshenv")).replace("FISH_SCRIPT", brief("hord.fish"));
  // Any shell can be at the far end. This has no character that one of them
  // would change inside single quotes.
  QString octal;
  for (const char c : text) octal += QString("\\%1").arg(uint(uint8_t(c)), 3, 8, QChar('0'));
  const auto command = "exec sh -c 'eval \"$(printf \"$0\")\"' '" + octal + "'";
  return "'" + QString(command).replace("'", "'\\''") + "'";
}

QProcess* startInShell(const QString& command, const QString& folder, QProcessEnvironment environment, QObject* parent) {
  auto* process = new QProcess(parent);
  if (!folder.isEmpty()) process->setWorkingDirectory(folder);
  // Every shell reads this in the same way, whatever its own rules for quoting.
  environment.insert("HORD_RUN", "unset HORD_RUN; printf '\\036'; " + command);
  process->setProcessEnvironment(environment);
  // An interactive shell would take over the terminal that Hord was started from.
  process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
  process->start(userShell(), {"-l", "-i", "-c", "exec sh -c \"$HORD_RUN\""});
  return process;
}

QProcess* runInShell(const QString& command, const QString& folder, QProcessEnvironment environment, int timeout, QObject* parent,
                     std::function<void(const ShellResult&)> done) {
  auto* process = startInShell(command, folder, std::move(environment), parent);
  process->closeWriteChannel();
  QObject::connect(process, &QProcess::finished, parent, [=](int code, QProcess::ExitStatus status) {
    process->deleteLater();
    const auto all = process->readAllStandardOutput();
    done({code, status == QProcess::CrashExit, all.mid(all.indexOf(kShellMark) + 1), complaint(process->readAllStandardError())});
  });
  QTimer::singleShot(timeout, process, [process] { stopInShell(process); });
  return process;
}

// Each program leads a session of its own, so this ends whatever it started too.
void stopInShell(QProcess* process) {
  if (const auto id = pid_t(process->processId()); id > 0) ::kill(-id, SIGKILL);
  process->kill();
}
