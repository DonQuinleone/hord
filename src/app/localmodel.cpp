#include "app/localmodel.h"

#include <unistd.h>

#include <algorithm>

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTimer>
#ifdef Q_OS_LINUX
#include <csignal>

#include <sys/prctl.h>
#endif

#include "app/settings.h"

namespace {

// One build of llama.cpp for every kind of computer: later ones have none for
// Intel Macs.
const QString kBuild = "b13171";
constexpr qint64 kGiB = qint64(1) << 30;
// Room for the longest text that is asked about, and the question.
constexpr int kContext = 8192;

}  // namespace

QString LocalModel::Offer::file() const { return QUrl(url).fileName(); }

const QList<LocalModel::Offer>& LocalModel::offers() {
  static const QList<Offer> list = {
      {"qwen2.5-1.5b", "Qwen2.5 1.5B",
       "https://huggingface.co/bartowski/Qwen2.5-1.5B-Instruct-GGUF/resolve/9eadc66189c7641e1ddd226b8267a9119b2ce2d4/Qwen2.5-1.5B-Instruct-Q4_K_M.gguf",
       986048768, "1adf0b11065d8ad2e8123ea110d1ec956dab4ab038eab665614adba04b6c3370"},
      {"llama3.2-3b", "Llama 3.2 3B",
       "https://huggingface.co/bartowski/Llama-3.2-3B-Instruct-GGUF/resolve/5ab33fa94d1d04e903623ae72c95d1696f09f9e8/Llama-3.2-3B-Instruct-Q4_K_M.gguf",
       2019377696, "6c1a2b41161032677be168d354123594c0e6e67d2b9227c84f296ad037c728ff"},
      {"qwen2.5-7b", "Qwen2.5 7B",
       "https://huggingface.co/bartowski/Qwen2.5-7B-Instruct-GGUF/resolve/8911e8a47f92bac19d6f5c64a2e2095bd2f7d031/Qwen2.5-7B-Instruct-Q4_K_M.gguf",
       4683074240, "65b8fcd92af6b4fefa935c625d1ac27ea29dcb6ee14589c55a8f115ceaaa1423"},
  };
  return list;
}

const LocalModel::Offer* LocalModel::offer(const QString& id) {
  for (const auto& offer : offers()) {
    if (offer.id == id) return &offer;
  }
  return nullptr;
}

const LocalModel::Offer& LocalModel::server() {
  static const QString base = "https://github.com/ggml-org/llama.cpp/releases/download/" + kBuild + "/llama-" + kBuild + "-bin-";
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
  static const Offer offer{"server", "llama.cpp", base + "macos-arm64.tar.gz", 17281988, "2aabc6be47f7287c30c734c6af2118a765b8e1db17bde84af3a34c134561d84b"};
#elif defined(Q_OS_MACOS)
  static const Offer offer{"server", "llama.cpp", base + "macos-x64.tar.gz", 12864698, "bae9cd399cb4d676a85c736edbc7c0ef4e186a5be615efd0b8d17bdaaff04b86"};
#elif defined(Q_PROCESSOR_ARM_64)
  static const Offer offer{"server", "llama.cpp", base + "ubuntu-arm64.tar.gz", 19460825, "3e4742f96a224d3e28f5eddb9e35dbe69927e63f9abde50fd42231038c4e237d"};
#else
  static const Offer offer{"server", "llama.cpp", base + "ubuntu-x64.tar.gz", 23947989, "9dfd06783e12d2d03db426fa77497f380acea847b8b3ce1c24b9d6b11b401e9b"};
#endif
  return offer;
}

QString LocalModel::recommended(qint64 memory, bool accelerated) {
  // Without a graphics chip, larger models would not answer in time.
  if (!accelerated) return memory < 16 * kGiB ? "qwen2.5-1.5b" : "llama3.2-3b";
  return memory < 12 * kGiB ? "qwen2.5-1.5b" : memory <= 24 * kGiB ? "llama3.2-3b" : "qwen2.5-7b";
}

QString LocalModel::recommended() {
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
  constexpr bool accelerated = true;
#else
  constexpr bool accelerated = false;
#endif
  return recommended(qint64(sysconf(_SC_PHYS_PAGES)) * sysconf(_SC_PAGE_SIZE), accelerated);
}

QString LocalModel::directory() {
  if (qEnvironmentVariableIsSet("HORD_HOME")) return Settings::directory();
  return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/hord";
}

QString LocalModel::serverPath() { return directory() + "/llama/llama-" + kBuild + "/llama-server"; }

QString LocalModel::modelPath(const Offer& offer) { return directory() + "/models/" + offer.file(); }

LocalModel::LocalModel(Settings* settings) : QObject(settings), settings_(settings) {
  connect(settings, &Settings::changed, this, &LocalModel::update);
  QTimer::singleShot(0, this, &LocalModel::update);
}

LocalModel::~LocalModel() {
  halt();
  if (server_) {
    server_->disconnect(this);
    server_->terminate();
    if (!server_->waitForFinished(2000)) server_->kill();
    server_->waitForFinished(1000);
  }
}

bool LocalModel::downloaded(const QString& id) const {
  const auto* found = offer(id);
  return found && QFileInfo(modelPath(*found)).size() == found->size && QFileInfo(serverPath()).isExecutable();
}

QString LocalModel::chosen() const {
  const auto name = settings_->redactModel();
  if (offer(name)) return name;
  return name.isEmpty() || name == "none" ? recommended() : QString();
}

void LocalModel::download(const QString& id) {
  const auto* model = offer(id);
  if (!model || !downloading_.isEmpty()) return;
  downloading_ = id;
  received_ = 0;
  percent_ = 0;
  total_ = (QFileInfo(serverPath()).isExecutable() ? 0 : server().size) + (QFileInfo(modelPath(*model)).size() == model->size ? 0 : model->size);
  if (!network_) network_ = new QNetworkAccessManager(this);
  emit changed();
  fetchNext();
}

void LocalModel::fetchNext() {
  const auto* model = offer(downloading_);
  if (!QFileInfo(serverPath()).isExecutable()) {
    const auto folder = directory() + "/llama";
    const auto archive = folder + "/" + server().file();
    return fetch(server(), archive, [this, folder, archive] {
      unpacking_ = new QProcess(this);
      connect(unpacking_, &QProcess::finished, this, [this, archive, tar = unpacking_.data()](int code, QProcess::ExitStatus status) {
        tar->deleteLater();
        QFile::remove(archive);
        if (status != QProcess::NormalExit || code != 0 || !QFileInfo(serverPath()).isExecutable()) return fail(tr("llama.cpp could not be unpacked"));
        fetchNext();
      });
      unpacking_->start("tar", {"-xzf", archive, "-C", folder});
    });
  }
  if (QFileInfo(modelPath(*model)).size() != model->size) return fetch(*model, modelPath(*model), [this] { fetchNext(); });
  downloading_.clear();
  broken_.clear();
  emit changed();
  update();
}

void LocalModel::fetch(const Offer& what, const QString& path, std::function<void()> then) {
  QDir().mkpath(QFileInfo(path).path());
  part_.setFileName(path + ".part");
  if (!part_.open(QIODevice::WriteOnly | QIODevice::Truncate)) return fail(part_.errorString());
  hash_.reset();
  reply_ = network_->get(QNetworkRequest(QUrl(what.url)));
  connect(reply_, &QNetworkReply::readyRead, this, [this] {
    const auto data = reply_->readAll();
    hash_.addData(data);
    if (part_.write(data) != data.size()) return fail(part_.errorString());
    received_ += data.size();
    if (const int percent = total_ ? int(received_ * 100 / total_) : 0; percent != percent_) {
      percent_ = percent;
      emit changed();
    }
  });
  connect(reply_, &QNetworkReply::finished, this, [this, what, path, then, reply = reply_.data()] {
    reply->deleteLater();
    reply_ = nullptr;
    if (reply->error() != QNetworkReply::NoError) return fail(reply->errorString());
    part_.close();
    if (part_.size() != what.size || hash_.result().toHex() != what.sha256) return fail(tr("%1 is not what was expected").arg(what.file()));
    QFile::remove(path);
    if (!part_.rename(path)) return fail(part_.errorString());
    // So that nothing removes it as if it were part of a download.
    part_.setFileName({});
    then();
  });
}

void LocalModel::halt() {
  if (reply_) {
    reply_->disconnect(this);
    reply_->abort();
    reply_->deleteLater();
  }
  if (unpacking_) {
    unpacking_->disconnect(this);
    unpacking_->kill();
    unpacking_->waitForFinished(1000);
    unpacking_->deleteLater();
  }
  if (part_.isOpen() || part_.exists()) {
    part_.close();
    part_.remove();
  }
}

void LocalModel::fail(const QString& why) {
  const auto* model = offer(downloading_);
  halt();
  downloading_.clear();
  emit changed();
  emit settings_->problem(tr("%1 could not be downloaded: %2").arg(model ? model->name : QString(), why));
}

void LocalModel::cancel() {
  if (downloading_.isEmpty()) return;
  halt();
  downloading_.clear();
  emit changed();
}

void LocalModel::remove(const QString& id) {
  const auto* model = offer(id);
  if (!model) return;
  if (downloading_ == id) cancel();
  if (serving_ == id) stop();
  QFile::remove(modelPath(*model));
  if (downloading_.isEmpty() && std::none_of(offers().begin(), offers().end(), [](const Offer& other) { return QFile::exists(modelPath(other)); })) {
    QDir(directory() + "/llama").removeRecursively();
    QDir(directory() + "/models").removeRecursively();
  }
  emit changed();
}

RedactModel LocalModel::model() {
  if (!settings_->redact() || settings_->redactWith() != "model") return {};
  if (const auto id = chosen(); !id.isEmpty() && downloaded(id)) {
    update();
    return server_ ? RedactModel{"none", address_, key_} : RedactModel{};
  }
  const auto name = settings_->redactModel();
  if (offer(name)) return {};
  return {name == "ollama" || name == "none" ? "" : name};
}

void LocalModel::update() {
  const auto id = chosen();
  if (!settings_->redact() || settings_->redactWith() != "model" || id.isEmpty() || !downloaded(id)) {
    // Turning it off and on again tries a broken one once more.
    broken_.clear();
    return stop();
  }
  if (id == broken_) return stop();
  if (server_ && serving_ == id) return;
  stop();
  QTcpServer probe;
  if (!probe.listen(QHostAddress::LocalHost, 0)) return;
  const auto port = probe.serverPort();
  probe.close();
  key_ = QByteArray::number(QRandomGenerator::system()->generate64(), 16) + QByteArray::number(QRandomGenerator::system()->generate64(), 16);
  address_ = QUrl(QString("http://127.0.0.1:%1").arg(port));
  serving_ = id;
  server_ = new QProcess(this);
  auto environment = QProcessEnvironment::systemEnvironment();
  // Not in its arguments, where other programs could read it.
  environment.insert("LLAMA_API_KEY", key_);
  server_->setProcessEnvironment(environment);
  server_->setStandardOutputFile(QProcess::nullDevice());
  server_->setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_LINUX
  // Ends with Hord, even if Hord does not end well.
  server_->setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGTERM); });
#endif
  connect(server_, &QProcess::finished, this, [this, server = server_.data()] {
    server->deleteLater();
    server_ = nullptr;
    broken_ = serving_;
    serving_.clear();
    emit settings_->problem(tr("The local model stopped"));
    emit changed();
  });
  connect(server_, &QProcess::errorOccurred, this, [this, server = server_.data()](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) return;
    server->deleteLater();
    server_ = nullptr;
    broken_ = serving_;
    serving_.clear();
    emit settings_->problem(tr("The local model could not start"));
    emit changed();
  });
  server_->start(serverPath(), {"--model", modelPath(*offer(id)), "--host", "127.0.0.1", "--port", QString::number(port), "--ctx-size", QString::number(kContext),
                                "--parallel", "1", "--no-webui", "--no-slots", "--offline"});
  emit changed();
}

void LocalModel::stop() {
  if (!server_) return;
  auto* server = server_.data();
  server_ = nullptr;
  server->disconnect(this);
  connect(server, &QProcess::finished, server, &QObject::deleteLater);
  QTimer::singleShot(3000, server, &QProcess::kill);
  server->terminate();
  serving_.clear();
  emit changed();
}
