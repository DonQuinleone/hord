#pragma once

#include <QProcessEnvironment>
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
