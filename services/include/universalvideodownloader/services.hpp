#pragma once

#include <universalvideodownloader/core.hpp>

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

#include <stop_token>

namespace universalvideodownloader {

struct Failure { QString message; };
struct Cancelled {};
void checkStop(std::stop_token stop);

struct Paths {
    QString home, tools, output;
};

struct Startup {
    Paths paths;
    QJsonObject settings;
    QJsonObject legacyAppearance;
    QJsonArray queue;
    QString warning;
    bool queueWritable = true;
};

Startup loadState();
void saveSettings(const Paths& paths, const QJsonObject& settings);
void saveQueue(const Paths& paths, const QByteArray& json);
QString toolsDirectory(const Paths& paths, const QJsonObject& settings);
QString libationExecutable(const QJsonObject& settings, const QString& tools);
void launchLibation(const QString& executable);
DownloadOptions downloadOptions(const QJsonObject& settings);
QJsonObject readObject(const QString& path);
void writeJson(const QString& path, const QByteArray& contents);
QString importText(const QString& path);
bool revealFile(const QString& path);

enum class Tool { YtDlp, Deno, Ffmpeg, GalleryDl, TwitchDownloader, Libation };
constexpr int toolCount = 6;
QString toolName(Tool tool);
QString toolExe(Tool tool);
QString toolFor(Mode mode);
QString localVersion(const QString& directory, Tool tool, std::stop_token stop);

struct Release {
    QString version, asset, url, sumsUrl, digest;
    qint64 size = 0;
};
using ToolProgress = std::function<void(const QString&, qint64, qint64)>;
Release latestRelease(Tool tool, bool nightly, std::stop_token stop);
void installTool(const QString& directory, Tool tool, const Release& release,
                 const ToolProgress& progress, std::stop_token stop);

struct DownloadRequest {
    QString url, directory, executable, tools;
    Mode mode;
    DownloadOptions options;
};
struct Update {
    Update(int kind, QString text = {}, bool error = false) : kind(kind), text(std::move(text)), error(error) {}
    int kind;
    QString text;
    bool error;
    double downloaded = 0, total = 0, speed = 0, eta = 0;
    int index = 0, count = 0;
};
using OnUpdate = std::function<void(Update)>;
void runDownload(const DownloadRequest& request, const OnUpdate& update, std::stop_token stop);
struct Book { QString id, title, authors, status; };
QList<Book> library(const QString& executable, bool refresh, std::stop_token stop);
QString booksFolder(const QString& executable, std::stop_token stop);
using Output = std::function<void(const QByteArray&, bool)>;
int runProcess(const QString& executable, const QString& tools, const QStringList& args,
               const Output& output, std::stop_token stop, int timeoutMs = 0);

struct ClipboardData { QString text, html; };
ClipboardData currentClipboard(std::stop_token stop);
QList<ClipboardData> clipboardHistory(std::stop_token stop);
}
