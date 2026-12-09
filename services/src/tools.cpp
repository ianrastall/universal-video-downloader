#include <universalvideodownloader/services.hpp>
#include <universalvideodownloader/version.hpp>

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>

#include <Windows.h>
#include <TlHelp32.h>
#include <winhttp.h>
#include <miniz.h>

#include <array>
#include <memory>

namespace universalvideodownloader {
namespace {

constexpr const char* names[]{"yt-dlp", "Deno", "FFmpeg", "gallery-dl", "TwitchDownloader", "Libation"};
constexpr const char* executables[]{"yt-dlp.exe", "deno.exe", "ffmpeg.exe", "gallery-dl.exe", "TwitchDownloaderCLI.exe", "LibationCli.exe"};
constexpr const char* manifestKeys[]{"yt-dlp", "deno", "ffmpeg", "gallery-dl", "TwitchDownloader"};

struct InternetClose {
    void operator()(void* handle) const noexcept { WinHttpCloseHandle(handle); }
};
using Internet = std::unique_ptr<void, InternetClose>;
using Chunk = std::function<void(QByteArrayView, qint64)>;

void httpGet(const QString& address, std::stop_token stop, const Chunk& output)
{
    checkStop(stop);
    const QUrl url(address, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != "https" || url.host().isEmpty() || !url.userInfo().isEmpty()) {
        throw Failure{"The release asset address is not a valid HTTPS URL."};
    }
    const auto agent = (QString("UniversalVideoDownloader/") + QString::fromLatin1(version())).toStdWString();
    Internet session(WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) throw Failure{"Could not start an HTTPS request."};
    WinHttpSetTimeouts(session.get(), 5000, 5000, 5000, 5000);
    Internet server(WinHttpConnect(session.get(), url.host().toStdWString().c_str(),
        static_cast<INTERNET_PORT>(url.port(443)), 0));
    const auto target = (url.path(QUrl::FullyEncoded) + (url.hasQuery() ? "?" + url.query(QUrl::FullyEncoded) : QString{})).toStdWString();
    Internet request(server ? WinHttpOpenRequest(server.get(), L"GET", target.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr);
    const auto networkError = [&] {
        return Failure{QString("Could not download from %1. Windows error %2.").arg(url.host()).arg(GetLastError())};
    };
    if (!request) throw networkError();
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy))
        || !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
        || !WinHttpReceiveResponse(request.get(), nullptr)) throw networkError();
    DWORD status = 0, size = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) throw networkError();
    if (status < 200 || status >= 300) throw Failure{QString("%1 returned HTTP %2.").arg(url.host()).arg(status)};
    DWORD length = 0;
    size = sizeof(length);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &length, &size, WINHTTP_NO_HEADER_INDEX);
    std::array<char, 65536> bytes{};
    for (;;) {
        checkStop(stop);
        DWORD read = 0;
        if (!WinHttpReadData(request.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read)) throw networkError();
        if (!read) break;
        output(QByteArrayView(bytes.data(), read), length);
    }
}

QByteArray fetch(const QString& path, std::stop_token stop)
{
    QByteArray data;
    httpGet(path, stop, [&](QByteArrayView bytes, qint64) {
        if (data.size() + bytes.size() > 16 * 1024 * 1024) throw Failure{"The release response is too large."};
        data.append(bytes.data(), bytes.size());
    });
    return data;
}

QJsonObject asset(const QJsonObject& release, const std::function<bool(const QString&)>& select)
{
    for (const auto& row : release["assets"].toArray()) {
        const auto item = row.toObject();
        if (select(item["name"].toString())) return item;
    }
    return {};
}

Release releaseFrom(const QJsonObject& rel, const QJsonObject& file, const QString& version, const QString& checksumName)
{
    const auto name = file["name"].toString();
    const auto sums = asset(rel, [&](const QString& candidate) { return !checksumName.isEmpty() && candidate == checksumName; });
    const auto digest = file["digest"].toString();
    return {version, name, file["browser_download_url"].toString(), sums["browser_download_url"].toString(),
        digest.startsWith("sha256:") ? digest.sliced(7) : QString{}, file["size"].toInteger()};
}

QString trimVersion(QString version)
{
    if (version.startsWith('v')) version.remove(0, 1);
    return version;
}

QString archiveName(const mz_zip_archive_file_stat& info)
{
    return QString::fromUtf8(info.m_filename);
}

bool safeArchivePath(const QString& path)
{
    static const QRegularExpression reserved(
        R"(^[. ]|[. ]$|[<>:"\\|?*\x00-\x1f]|^(?:CON|PRN|AUX|NUL|COM[0-9¹²³]|LPT[0-9¹²³])(?:\.|$))",
        QRegularExpression::CaseInsensitiveOption);
    for (const auto& segment : path.split('/')) {
        if (segment.isEmpty() || reserved.match(segment).hasMatch()) return false;
    }
    return true;
}

QString libationPrefix(mz_zip_archive& zip)
{
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
        mz_zip_archive_file_stat info{};
        if (!mz_zip_reader_file_stat(&zip, i, &info) || info.m_is_directory) continue;
        const auto path = archiveName(info);
        if (path == "LibationCli.exe") return "";
        if (path.endsWith("/LibationCli.exe")) return path.chopped(15);
    }
    throw Failure{"The Libation archive does not contain LibationCli.exe."};
}

QStringList unpack(const QString& archive, const QDir& destination, Tool tool, std::stop_token stop)
{
    QFile file(archive);
    if (!file.open(QIODevice::ReadOnly)) throw Failure{"Could not open the verified archive."};
    mz_zip_archive zip{};
    zip.m_pIO_opaque = &file;
    zip.m_pRead = [](void* context, mz_uint64 offset, void* output, size_t size) -> size_t {
        auto& source = *static_cast<QFile*>(context);
        if (!source.seek(static_cast<qint64>(offset))) return 0;
        return static_cast<size_t>(std::max<qint64>(0, source.read(static_cast<char*>(output), static_cast<qint64>(size))));
    };
    if (!mz_zip_reader_init(&zip, static_cast<mz_uint64>(file.size()), 0)) throw Failure{"The verified release archive could not be opened."};
    struct CloseZip { mz_zip_archive& zip; ~CloseZip() { mz_zip_reader_end(&zip); } } close{zip};
    const auto prefix = tool == Tool::Libation ? libationPrefix(zip) : QString{};
    QStringList namesFound;
    QSet<QString> seen;
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
        checkStop(stop);
        mz_zip_archive_file_stat info{};
        if (!mz_zip_reader_file_stat(&zip, i, &info) || info.m_is_directory) continue;
        const auto path = archiveName(info);
        const auto segments = path.split('/');
        auto name = segments.last();
        if (tool == Tool::Ffmpeg) {
            if (segments.size() < 2 || segments[segments.size() - 2] != "bin"
                || (!name.endsWith(".exe") && !name.endsWith(".dll"))) continue;
        } else if (tool == Tool::Libation) {
            if (!path.startsWith(prefix)) continue;
            name = path.sliced(prefix.size());
        } else if (name != toolExe(tool)) continue;
        const auto key = name.toCaseFolded();
        if (!safeArchivePath(name) || seen.contains(key)) {
            throw Failure{"The release archive contains an unsafe or duplicate tool file name."};
        }
        seen.insert(key);
        const auto target = destination.filePath(name);
        if (!QDir().mkpath(QFileInfo(target).absolutePath())) throw Failure{"Could not create a staged tool folder."};
        QFile extracted(target);
        if (!extracted.open(QIODevice::WriteOnly | QIODevice::NewOnly)) throw Failure{"Could not create a staged tool file."};
        struct Sink { QFile& file; std::stop_token stop; } sink{extracted, stop};
        const auto write = [](void* context, mz_uint64, const void* bytes, size_t size) -> size_t {
            auto& sink = *static_cast<Sink*>(context);
            if (sink.stop.stop_requested()) return 0;
            return static_cast<size_t>(std::max<qint64>(0, sink.file.write(static_cast<const char*>(bytes), static_cast<qint64>(size))));
        };
        if (!mz_zip_reader_extract_to_callback(&zip, i, write, &sink, 0) || !extracted.flush()) {
            checkStop(stop);
            throw Failure{QString("Could not unpack %1.").arg(name)};
        }
        namesFound.append(name);
    }
    return namesFound;
}

bool libationRunning(const QString& folder)
{
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) throw Failure{"Could not check for running Libation processes."};
    struct Close { HANDLE handle; ~Close() { CloseHandle(handle); } } close{snapshot};
    PROCESSENTRY32W entry{sizeof(PROCESSENTRY32W)};
    const auto prefix = QDir::fromNativeSeparators(folder) + '/';
    for (auto found = Process32FirstW(snapshot, &entry); found; found = Process32NextW(snapshot, &entry)) {
        const auto name = QString::fromWCharArray(entry.szExeFile);
        if (name.compare("Libation.exe", Qt::CaseInsensitive) && name.compare("LibationCli.exe", Qt::CaseInsensitive)) continue;
        const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t path[32768];
        DWORD size = static_cast<DWORD>(std::size(path));
        const auto read = QueryFullProcessImageNameW(process, 0, path, &size);
        CloseHandle(process);
        if (read && QDir::fromNativeSeparators(QString::fromWCharArray(path, size)).startsWith(prefix, Qt::CaseInsensitive)) return true;
    }
    return false;
}

void publishLibation(const QDir& tools, const QString& expanded, QTemporaryDir& staging, const Release& release)
{
    const auto live = tools.filePath("Libation");
    const auto previous = staging.filePath("previous-libation");
    const bool installed = QFileInfo::exists(live);
    if (installed) {
        if (!QFileInfo(QDir(live).filePath(".uvd-version.json")).isFile()) {
            throw Failure{"The tools folder already contains an unmanaged Libation package. Select its folder in Settings to use it."};
        }
        if (libationRunning(live)) throw Failure{"Close Libation before updating it."};
        const auto configuration = QDir(live).filePath("appsettings.json");
        if (QFileInfo::exists(configuration)) {
            QFile file(configuration);
            if (!file.open(QIODevice::ReadOnly)) throw Failure{"Could not preserve Libation’s appsettings.json."};
            const auto settings = file.readAll();
            if (file.error() != QFileDevice::NoError) throw Failure{"Could not read Libation’s appsettings.json."};
            writeJson(QDir(expanded).filePath("appsettings.json"), settings);
        }
    }
    writeJson(QDir(expanded).filePath(".uvd-version.json"),
        QJsonDocument(QJsonObject{{"version", release.version}}).toJson(QJsonDocument::Compact));
    if (installed && !QDir().rename(live, previous)) throw Failure{"Could not move the previous Libation package. Close Libation and retry."};
    if (QDir().rename(expanded, live)) return;
    if (installed && !QDir().rename(previous, live)) {
        staging.setAutoRemove(false);
        throw Failure{QString("Could not restore the previous Libation package. It is at %1.").arg(previous)};
    }
    throw Failure{"Could not install the new Libation package."};
}

} // namespace

QString toolName(Tool tool) { return names[static_cast<int>(tool)]; }
QString toolExe(Tool tool) { return executables[static_cast<int>(tool)]; }

QString toolFor(Mode mode)
{
    if (mode == Mode::Gallery) return toolName(Tool::GalleryDl);
    if (mode == Mode::Audiobook) return "Libation";
    if (mode >= Mode::TwitchVideo && mode <= Mode::TwitchChatVideo) return toolName(Tool::TwitchDownloader);
    return toolName(Tool::YtDlp);
}

QString localVersion(const QString& directory, Tool tool, std::stop_token stop)
{
    if (tool == Tool::Libation) {
        const QDir folder(QDir(directory).filePath("Libation"));
        if (!QFileInfo(folder.filePath(toolExe(tool))).isFile()) return {};
        try { return readObject(folder.filePath(".uvd-version.json"))["version"].toString("Unknown"); }
        catch (const Failure&) { return "Unknown"; }
    }
    const auto exe = QDir(directory).filePath(toolExe(tool));
    if (!QFileInfo(exe).isFile()) return {};
    QString firstOut, firstErr;
    try {
        const int exit = runProcess(exe, directory, tool == Tool::Ffmpeg ? QStringList{"-hide_banner", "-version"} : QStringList{"--version"},
            [&](const QByteArray& bytes, bool error) {
                auto& first = error ? firstErr : firstOut;
                if (first.isEmpty()) first = QString::fromUtf8(bytes).trimmed();
            }, stop, 20000);
        if (exit == 0 || (tool == Tool::TwitchDownloader && exit == 1)) {
            const auto line = firstOut.isEmpty() ? firstErr : firstOut;
            if (tool == Tool::Deno && line.startsWith("deno ")) return line.section(' ', 1, 1);
            if (tool == Tool::Ffmpeg && line.startsWith("ffmpeg version ")) {
                const auto version = line.section(' ', 2, 2);
                return version.startsWith("N-") ? version.section('-', 0, 2) : version;
            }
            constexpr QLatin1StringView twitchPrefix("TwitchDownloaderCLI ");
            if (tool == Tool::TwitchDownloader && line.startsWith(twitchPrefix)) {
                return line.sliced(twitchPrefix.size()).section('+', 0, 0);
            }
            if ((tool == Tool::YtDlp || tool == Tool::GalleryDl) && !line.isEmpty()) return line;
        }
    } catch (const Failure&) {
        // An installed executable can exist even if its version command fails.
    }
    return "Unknown";
}

Release latestRelease(Tool tool, bool nightly, std::stop_token stop)
{
    const QString github = "https://api.github.com/repos/";
    if (tool == Tool::Ffmpeg) {
        const auto releases = QJsonDocument::fromJson(fetch(github + "BtbN/FFmpeg-Builds/releases?per_page=10", stop)).array();
        const QString suffix = "-win64-gpl-shared.zip";
        for (const auto& entry : releases) {
            const auto rel = entry.toObject();
            if (!rel["tag_name"].toString().startsWith("autobuild-")) continue;
            const auto file = asset(rel, [&](const QString& name) { return name.startsWith("ffmpeg-N-") && name.endsWith(suffix); });
            if (!file.isEmpty()) {
                auto name = file["name"].toString();
                return releaseFrom(rel, file, name.sliced(7, name.size() - 7 - suffix.size()), "checksums.sha256");
            }
        }
        throw Failure{"No FFmpeg master build was found in the recent releases."};
    }

    QString endpoint, fileName, sums;
    switch (tool) {
    case Tool::YtDlp:
        endpoint = github + (nightly ? "yt-dlp/yt-dlp-nightly-builds" : "yt-dlp/yt-dlp") + "/releases/latest";
        fileName = "yt-dlp.exe";
        sums = "SHA2-256SUMS";
        break;
    case Tool::Deno:
        endpoint = github + "denoland/deno/releases/latest";
        fileName = "deno-x86_64-pc-windows-msvc.zip";
        sums = fileName + ".sha256sum";
        break;
    case Tool::GalleryDl:
        endpoint = "https://codeberg.org/api/v1/repos/mikf/gallery-dl/releases/latest";
        fileName = "gallery-dl.exe";
        sums = "SHA256SUMS";
        break;
    case Tool::TwitchDownloader:
        endpoint = github + "lay295/TwitchDownloader/releases/latest";
        break;
    case Tool::Libation:
        endpoint = github + "rmcrackan/Libation/releases/latest";
        break;
    case Tool::Ffmpeg:
        break;
    }
    const auto rel = QJsonDocument::fromJson(fetch(endpoint, stop)).object();
    const auto tag = rel["tag_name"].toString();
    if (tool == Tool::TwitchDownloader) fileName = "TwitchDownloaderCLI-" + tag + "-Windows-x64.zip";
    if (tool == Tool::Libation) {
        const auto file = asset(rel, [](const QString& name) {
            return name.startsWith("Libation.") &&
                (name.endsWith("-windows-chardonnay-x64.zip") || name.endsWith("-win-chardonnay-x64.zip"));
        });
        if (tag.isEmpty() || file.isEmpty()) throw Failure{"No Libation Chardonnay x64 ZIP was found in the official release."};
        return releaseFrom(rel, file, trimVersion(tag), {});
    }
    const auto file = asset(rel, [&](const QString& name) { return name == fileName; });
    if (tag.isEmpty() || file.isEmpty()) throw Failure{QString("No %1 Windows asset was found in the release.").arg(toolName(tool))};
    return releaseFrom(rel, file, trimVersion(tag), sums);
}

void installTool(const QString& directory, Tool tool, const Release& release,
                 const ToolProgress& progress, std::stop_token stop)
{
    const auto report = [&](const QString& phase) { progress(phase, 0, 0); };
    const QDir tools(directory);
    if (!QDir().mkpath(directory)) throw Failure{"Could not create the tools folder."};
    QTemporaryDir staging(tools.filePath(".uvd-tool-XXXXXX"));
    if (!staging.isValid()) throw Failure{"Could not create a temporary tools folder."};
    auto expected = release.digest.toLatin1().toLower();
    if (!release.sumsUrl.isEmpty()) {
        const auto sums = fetch(release.sumsUrl, stop);
        expected = QByteArray::fromStdString(checksum(sums.toStdString(), release.asset.toStdString()));
    }
    static const QRegularExpression sha("^[0-9a-f]{64}$");
    if (!sha.match(QString::fromLatin1(expected)).hasMatch()) {
        throw Failure{QString("The release publishes no SHA-256 for %1.").arg(release.asset)};
    }

    const auto archive = staging.filePath("download");
    QFile output(archive);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) throw Failure{"Could not stage the tool download."};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 done = 0;
    QElapsedTimer clock;
    clock.start();
    const auto phase = "Downloading " + release.asset;
    report(phase);
    httpGet(release.url, stop, [&](QByteArrayView bytes, qint64 total) {
        if (output.write(bytes.data(), bytes.size()) != bytes.size()) throw Failure{"Could not write the tool download."};
        hash.addData(bytes);
        done += bytes.size();
        if (clock.hasExpired(100)) {
            progress(phase, done, total > 0 ? total : release.size);
            clock.restart();
        }
    });
    if (!output.flush()) throw Failure{"Could not finish writing the tool download."};
    output.close();
    report("Verifying checksum");
    if (hash.result().toHex() != expected) {
        throw Failure{QString("SHA-256 verification failed for %1. No tool files were installed.").arg(release.asset)};
    }

    report("Unpacking");
    const auto expanded = staging.filePath("files");
    const auto backup = staging.filePath("backup");
    if (!QDir().mkpath(expanded) || !QDir().mkpath(backup)) throw Failure{"Could not stage the new tool files."};
    const QDir from(expanded), old(backup);
    QStringList files;
    if (tool == Tool::YtDlp || tool == Tool::GalleryDl) {
        files.append(toolExe(tool));
        if (!QFile::rename(archive, from.filePath(files.first()))) throw Failure{"Could not stage the tool executable."};
    } else {
        files = unpack(archive, from, tool, stop);
    }
    if (!files.contains(toolExe(tool)) || (tool == Tool::Ffmpeg && !files.contains("ffprobe.exe"))
        || (tool == Tool::Libation && !files.contains("Libation.exe"))) {
        throw Failure{"The release is missing a required executable."};
    }
    checkStop(stop);
    report("Installing");
    if (tool == Tool::Libation) {
        publishLibation(tools, expanded, staging, release);
        return;
    }

    const auto manifestPath = tools.filePath(".uvd-tools.json");
    QJsonObject manifest;
    try { if (QFileInfo::exists(manifestPath)) manifest = readObject(manifestPath); } catch (const Failure&) {}
    auto versions = manifest["versions"].toObject();
    versions[manifestKeys[static_cast<int>(tool)]] = release.version;
    manifest["versions"] = versions;
    auto affected = files;
    if (tool == Tool::Ffmpeg) {
        const QRegularExpression library("^(avcodec|avdevice|avfilter|avformat|avutil|postproc|swresample|swscale)-.*\\.dll$",
            QRegularExpression::CaseInsensitiveOption);
        for (const auto& name : tools.entryList(QDir::Files)) {
            if (library.match(name).hasMatch() && !affected.contains(name, Qt::CaseInsensitive)) affected.append(name);
        }
        manifest["ffmpegFiles"] = QJsonArray::fromStringList(files);
    }

    QStringList moved, published;
    try {
        for (const auto& name : affected) {
            const auto path = tools.filePath(name);
            if (!QFileInfo::exists(path)) continue;
            if (!QFile::rename(path, old.filePath(name))) throw Failure{QString("Could not replace %1. Close programs using it and retry.").arg(path)};
            moved.append(name);
        }
        for (const auto& name : files) {
            if (!QFile::rename(from.filePath(name), tools.filePath(name))) throw Failure{QString("Could not install %1.").arg(name)};
            published.append(name);
        }
        writeJson(manifestPath, QJsonDocument(manifest).toJson());
    } catch (...) {
        bool restored = true;
        for (const auto& name : published) restored &= QFile::remove(tools.filePath(name));
        for (const auto& name : moved) restored &= QFile::rename(old.filePath(name), tools.filePath(name));
        if (!restored) {
            staging.setAutoRemove(false);
            throw Failure{QString("Could not restore all previous tool files. The backup is at %1.").arg(backup)};
        }
        throw;
    }
}
}
