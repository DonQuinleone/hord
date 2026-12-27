#pragma once

#include <functional>

#include <QProcess>
#include <QString>
#include <QStringList>

// The user's login shell. An app started from the desktop may not have SHELL.
QString userShell();

// The command line for a login shell that marks where its prompts, commands
// and output begin. Any other shell than bash, zsh and fish starts as usual.
// The scripts for it are kept in the given directory.
QStringList markedShell(const QString& directory, QProcessEnvironment& environment);

// The same for the far end of an SSH connection, quoted as one argument for the
// ssh command line. It carries the scripts with it.
QString markedRemoteShell();

struct ShellResult {
  int status = 0;
  // Whether it took too long.
  bool stopped = false;
  QByteArray output;
  // What it said went wrong, in one line.
  QString complaint;
};

// Printed before a command's own output, because a shell may greet the user
// first.
constexpr char kShellMark = 0x1e;

// Starts a command with everything the user's own shell sets up, but without a
// terminal.
QProcess* startInShell(const QString& command, const QString& folder, QProcessEnvironment environment, QObject* parent);
// Does the same and waits for it to end, with nothing to read. Nothing is
// called back once the parent is gone.
QProcess* runInShell(const QString& command, const QString& folder, QProcessEnvironment environment, int timeout, QObject* parent,
                     std::function<void(const ShellResult&)> done);
void stopInShell(QProcess* process);
