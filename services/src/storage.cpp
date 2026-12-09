#include <universalvideodownloader/services.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QStringDecoder>
#include <QUuid>
#include <QVariant>

#include <Windows.h>
#include <ShlObj.h>
#include <algorithm>
#include <memory>

namespace universalvideodownloader {
namespace {

Paths pathsForUser()
{
    auto home = qEnvironmentVariable("UVD_HOME").trimmed();
    if (home.isEmpty()) home = QDir(qEnvironmentVariable("LOCALAPPDATA", QDir::homePath())).filePath("UniversalVideoDownloader");
    PWSTR folder = nullptr;
    const auto result = SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_DONT_VERIFY, nullptr, &folder);
    const auto videos = SUCCEEDED(result) ? QString::fromWCharArray(folder) : QDir::homePath();
    CoTaskMemFree(folder);
    return {QDir(home).absolutePath(), QDir(home).filePath("tools"), QDir(videos).filePath("yt-dlp")};
}

std::unique_ptr<QSettings> preferences(const Paths& paths)
{
    if (!qEnvironmentVariable("UVD_HOME").trimmed().isEmpty()) {
        return std::make_unique<QSettings>(QDir(paths.home).filePath("titania.ini"), QSettings::IniFormat);
    }
    return std::make_unique<QSettings>("Titania", "Universal Video Downloader");
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw Failure{QString("Could not read %1. %2").arg(path, file.errorString())};
    const auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) throw Failure{QString("Could not read %1. %2").arg(path, file.errorString())};
    return bytes;
}

QJsonDocument readJson(const QString& path)
{
    QJsonParseError error;
    const auto doc = QJsonDocument::fromJson(readFile(path), &error);
    if (error.error != QJsonParseError::NoError) throw Failure{QString("Invalid JSON in %1. %2").arg(path, error.errorString())};
    return doc;
}

QJsonObject defaults(const Paths& paths)
{
    return {{"outputDirectory", paths.output}, {"outputTemplate", "%(title)s [%(id)s].%(ext)s"},
        {"defaultMode", "Video"}, {"container", "Mkv"}, {"maxHeight", 0}, {"audioFormat", "Best"},
        {"concurrency", 2}, {"startQueueAutomatically", true}, {"embedMetadata", true},
        {"embedThumbnail", true}, {"embedSubtitles", false}, {"subtitleLanguages", "en.*"},
        {"singleVideoFromPlaylistLinks", true}, {"useDownloadArchive", false}, {"cookiesFromBrowser", ""},
        {"rateLimit", ""}, {"extraArguments", ""}, {"watchClipboard", true}, {"autoQueueClipboardLinks", false},
        {"linkFilter", "KnownSites"}, {"extraSites", QJsonArray{}}, {"toolsDirectory", ""}, {"libationDirectory", ""},
        {"ytDlpChannel", "Stable"}, {"checkForToolUpdatesOnStartup", true}, {"installToolUpdatesAutomatically", true}};
}

QString preserveInvalid(const QString& path)
{
    const auto backup = path + ".invalid-" + QUuid::createUuid().toString(QUuid::Id128);
    return QFile::copy(path, backup) ? backup : QString{};
}

} // namespace

QJsonObject readObject(const QString& path)
{
    const auto doc = readJson(path);
    if (!doc.isObject()) throw Failure{QString("Expected a JSON object in %1.").arg(path)};
    return doc.object();
}

void writeJson(const QString& path, const QByteArray& contents)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) throw Failure{QString("Could not create the folder for %1.").arg(path)};
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit()) {
        throw Failure{QString("Could not save %1. %2").arg(path, file.errorString())};
    }
}

Startup loadState()
{
    Startup state;
    state.paths = pathsForUser();
    state.settings = defaults(state.paths);
    auto settings = preferences(state.paths);
    const auto settingsPath = QDir(state.paths.home).filePath("settings.json");
    auto saved = QJsonDocument::fromJson(settings->value("downloads/preferences").toByteArray()).object();
    if (!settings->contains("downloads/preferences") && QFileInfo::exists(settingsPath)) {
        try {
            saved = readObject(settingsPath);
            state.legacyAppearance = saved;
        } catch (const Failure& failure) {
            state.warning = failure.message;
        }
    }
    for (auto it = state.settings.begin(); it != state.settings.end(); ++it) {
        const auto value = saved.value(it.key());
        if (value.type() == (*it).type()) *it = value;
    }
    const auto directory = state.settings["outputDirectory"].toString().trimmed();
    state.settings["outputDirectory"] = directory.isEmpty() ? state.paths.output : directory;
    state.settings["concurrency"] = std::clamp(state.settings["concurrency"].toInt(), 1, 8);

    if (!settings->contains("downloads/preferences")) saveSettings(state.paths, state.settings);
    const auto queuePath = QDir(state.paths.home).filePath("queue.json");
    if (!QFileInfo::exists(queuePath)) return state;
    try {
        const auto queue = readJson(queuePath);
        if (!queue.isArray()) throw Failure{"The saved queue does not contain a list."};
        state.queue = queue.array();
        for (const auto& item : state.queue) {
            if (!item.isObject() || item.toObject()["url"].toString().isEmpty()
                || !readMode(item.toObject()["mode"].toString("Video").toStdString())) {
                throw Failure{"The saved queue contains an invalid download entry."};
            }
        }
    } catch (const Failure& failure) {
        state.queue = {};
        const auto backup = preserveInvalid(queuePath);
        state.queueWritable = !backup.isEmpty();
        if (!state.warning.isEmpty()) state.warning += ' ';
        state.warning += failure.message + (state.queueWritable
            ? QString(" A recovery copy is at %1.").arg(backup)
            : " Queue saving is disabled until the file can be read.");
    }
    return state;
}

void saveSettings(const Paths& paths, const QJsonObject& settings)
{
    auto store = preferences(paths);
    store->setValue("downloads/preferences", QJsonDocument(settings).toJson(QJsonDocument::Compact));
    store->sync();
    if (store->status() != QSettings::NoError) throw Failure{"Could not save download settings."};
}

void saveQueue(const Paths& paths, const QByteArray& json)
{
    writeJson(QDir(paths.home).filePath("queue.json"), json);
}

QString toolsDirectory(const Paths& paths, const QJsonObject& settings)
{
    const auto selected = settings["toolsDirectory"].toString().trimmed();
    if (!selected.isEmpty()) return QDir(selected).absolutePath();
    const auto app = QCoreApplication::applicationDirPath();
    for (const auto& folder : {app + "/tools", app}) {
        if (QFileInfo::exists(QDir(folder).filePath(toolExe(Tool::YtDlp)))) return folder;
    }
    return paths.tools;
}

QString libationExecutable(const QJsonObject& settings, const QString& tools)
{
    const auto selected = settings["libationDirectory"].toString().trimmed();
    const auto from = [](const QString& folder) {
        const auto file = QDir(folder).absoluteFilePath("LibationCli.exe");
        return QFileInfo(file).isFile() ? file : QString{};
    };
    if (!selected.isEmpty()) return from(selected);
    if (const auto managed = from(QDir(tools).filePath("Libation")); !managed.isEmpty()) return managed;
    for (const auto* key : {"HKEY_CURRENT_USER", "HKEY_LOCAL_MACHINE"}) {
        QSettings registry(QString(key) + "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", QSettings::NativeFormat);
        for (const auto& group : registry.childGroups()) {
            const auto name = registry.value(group + "/DisplayName").toString();
            const auto folder = registry.value(group + "/InstallLocation").toString();
            if ((name == "Libation" || name.startsWith("Libation (", Qt::CaseInsensitive)) && !folder.isEmpty()) {
                if (const auto file = from(folder); !file.isEmpty()) return file;
            }
        }
    }
    return {};
}

DownloadOptions downloadOptions(const QJsonObject& s)
{
    const auto str = [&](const char* key) { return s[key].toString().trimmed().toStdString(); };
    const auto flag = [&](const char* key) { return s[key].toBool(); };
    DownloadOptions o;
    o.directory = str("outputDirectory");
    if (const auto value = str("outputTemplate"); !value.empty()) o.outputTemplate = value;
    o.container = s["container"].toString().toLower().toStdString();
    o.height = s["maxHeight"].toInt();
    o.audio = s["audioFormat"].toString().toLower().toStdString();
    o.metadata = flag("embedMetadata");
    o.thumbnail = flag("embedThumbnail");
    o.subtitles = flag("embedSubtitles");
    o.languages = str("subtitleLanguages");
    o.singleVideo = flag("singleVideoFromPlaylistLinks");
    o.archive = flag("useDownloadArchive");
    o.cookies = str("cookiesFromBrowser");
    o.rate = str("rateLimit");
    o.extra = str("extraArguments");
    return o;
}

QString importText(const QString& path)
{
    const auto bytes = readFile(path);
    const auto encoding = QStringConverter::encodingForData(bytes).value_or(QStringConverter::Utf8);
    return QStringDecoder(encoding)(bytes);
}
}

bool universalvideodownloader::revealFile(const QString& path)
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return false;
    PIDLIST_ABSOLUTE id = nullptr;
    const auto parsed = SHParseDisplayName(QDir::toNativeSeparators(path).toStdWString().c_str(), nullptr, &id, 0, nullptr);
    const auto selected = SUCCEEDED(parsed) && SUCCEEDED(SHOpenFolderAndSelectItems(id, 0, nullptr, 0));
    CoTaskMemFree(id);
    CoUninitialize();
    return selected;
}
