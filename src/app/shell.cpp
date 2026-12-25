#include "app/shell.h"

#include <pwd.h>
#include <unistd.h>

#include <QFile>

QString userShell() {
  if (const auto shell = qEnvironmentVariable("SHELL"); !shell.isEmpty()) return shell;
  if (const auto* user = getpwuid(getuid()); user && user->pw_shell && *user->pw_shell) return QFile::decodeName(user->pw_shell);
  return "/bin/sh";
}
