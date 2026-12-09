#include <universalvideodownloader/services.hpp>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>

#include <Windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <memory>

namespace universalvideodownloader {
namespace {

struct CloseHandleDeleter {
    void operator()(void* handle) const noexcept { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, CloseHandleDeleter>;

bool attachAndResume(HANDLE job, DWORD pid)
{
    Handle child(OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, pid));
    if (!child || !AssignProcessToJobObject(job, child.get())) return false;
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    Handle threads(snapshot);
    THREADENTRY32 entry{sizeof(THREADENTRY32)};
    for (auto found = Thread32First(snapshot, &entry); found; found = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != pid) continue;
        Handle thread(OpenThread(THREAD_SUSPEND_RESUME, FALSE, entry.th32ThreadID));
        if (thread && ResumeThread(thread.get()) != DWORD(-1)) return true;
    }
    return false;
}

void consumeLines(QByteArray& buffer, QByteArray next, bool error, const Output& receive, bool flush)
{
    buffer.append(next);
    qsizetype start = 0;
    for (qsizetype i = 0; i < buffer.size(); ++i) {
        if (buffer[i] != '\n' && buffer[i] != '\r') continue;
        const auto line = buffer.sliced(start, i - start).trimmed();
        if (!line.isEmpty()) receive(line, error);
        start = i + 1;
    }
    if (start) buffer.remove(0, start);
    if (flush || buffer.size() > 1024 * 1024) {
        if (!buffer.isEmpty()) receive(buffer, error);
        buffer.clear();
    }
}

QStringList qtArgs(const Strings& arguments)
{
    QStringList result;
    for (const auto& argument : arguments) result.append(QString::fromStdString(argument));
    return result;
}

bool validBookId(const QString& id)
{
    return id.size() == 10 && std::ranges::all_of(id, [](QChar c) {
        const auto u = c.unicode();
        return (u >= '0' && u <= '9') || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
    });
}

void requireLibation(const QString& executable)
{
    if (executable.isEmpty()) throw Failure{"Install Libation from Tools or choose its folder in Settings. Open Libation to add your Audible account."};
}

} // namespace

void checkStop(std::stop_token stop)
{
    if (stop.stop_requested()) throw Cancelled{};
}

void launchLibation(const QString& executable)
{
    requireLibation(executable);
    const QDir folder = QFileInfo(executable).absoluteDir();
    const auto visual = folder.filePath("Libation.exe");
    if (!QFileInfo(visual).isFile() || !QProcess::startDetached(visual, {}, folder.absolutePath())) {
        throw Failure{"Could not open Libation. Check its installation folder in Settings."};
    }
}

int runProcess(const QString& executable, const QString& tools, const QStringList& args,
               const Output& output, std::stop_token stop, int timeoutMs)
{
    checkStop(stop);
    Handle job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        throw Failure{"Could not create a Windows job for the downloader."};
    }
    QProcess process;
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* setup) {
        setup->flags |= CREATE_NO_WINDOW | CREATE_SUSPENDED;
    });
    process.setProgram(QDir::toNativeSeparators(executable));
    process.setArguments(args);
    process.setWorkingDirectory(QFileInfo(executable).absolutePath());
    auto environment = QProcessEnvironment::systemEnvironment();
    if (!tools.isEmpty()) environment.insert("PATH", QDir::toNativeSeparators(tools) + ';' + environment.value("PATH"));
    environment.insert("PYTHONIOENCODING", "utf-8");
    environment.insert("PYTHONUTF8", "1");
    process.setProcessEnvironment(environment);
    process.start();
    if (!process.waitForStarted(5000)) {
        throw Failure{QString("Could not start %1. %2").arg(QFileInfo(executable).fileName(), process.errorString())};
    }
    if (!attachAndResume(job.get(), static_cast<DWORD>(process.processId()))) {
        process.kill();
        process.waitForFinished(2000);
        throw Failure{"Could not attach the downloader to its Windows job."};
    }
    process.closeWriteChannel();

    QByteArray stdoutBuffer, stderrBuffer;
    const auto drain = [&](bool flush) {
        consumeLines(stdoutBuffer, process.readAllStandardOutput(), false, output, flush);
        consumeLines(stderrBuffer, process.readAllStandardError(), true, output, flush);
    };
    QElapsedTimer timer;
    timer.start();
    try {
        while (process.state() != QProcess::NotRunning) {
            checkStop(stop);
            if (timeoutMs && timer.hasExpired(timeoutMs)) throw Failure{"The tool did not respond in time."};
            process.waitForReadyRead(80);
            drain(false);
        }
        drain(true);
        checkStop(stop);
    } catch (...) {
        TerminateJobObject(job.get(), 1);
        process.waitForFinished(2000);
        throw;
    }
    if (process.exitStatus() == QProcess::CrashExit) throw Failure{"The downloader closed unexpectedly."};
    return process.exitCode();
}

void runDownload(const DownloadRequest& request, const OnUpdate& update, std::stop_token stop)
{
    const auto process = [&](const QStringList& args, const Output& receive) {
        return runProcess(request.executable, request.tools, args, receive, stop);
    };
    QString lastError;
    const auto log = [&](const QByteArray& bytes, bool error) {
        const auto text = QString::fromUtf8(bytes);
        if (error) lastError = text;
        update({UVD_LOG, text, error});
    };
    const auto requireSuccess = [&](int exit) {
        if (exit != 0) throw Failure{lastError.isEmpty() ? QString("The downloader exited with code %1. See the log.").arg(exit) : lastError};
    };
    const auto stage = [&](const QString& text) { update({UVD_STAGE, text}); };
    const auto saved = [&](const QString& path) { update({UVD_FILE, path}); update({UVD_LOG, "Saved: " + path}); };
    const auto outputFolder = [&](const QString& subfolder) {
        const auto folder = QDir(request.directory).absoluteFilePath(subfolder);
        if (!QDir().mkpath(folder)) throw Failure{QString("Could not create %1.").arg(folder)};
        return folder;
    };

    if (request.mode == Mode::Audiobook) {
        requireLibation(request.executable);
        const auto id = request.url.section('/', -1);
        if (!validBookId(id)) throw Failure{"Select a title from Audible Library."};
        stage("Downloading audiobook");
        bool completed = false;
        requireSuccess(process({"liberate", "--id", id}, [&](const QByteArray& line, bool error) {
            completed |= !error && line.startsWith("DownloadDecryptBook Completed:");
            log(line, error);
        }));
        if (!completed) throw Failure{"Libation did not report a completed audiobook. Check the title and sign-in in Libation."};
        return;
    }

    if (!QFileInfo(request.executable).isFile()) throw Failure{QString("Install %1 from Tools, then retry.").arg(toolFor(request.mode))};
    if (request.mode == Mode::Gallery) {
        const auto folder = outputFolder("Galleries");
        auto args = QStringList{"--no-input", "--no-colors", "--destination", folder, "--Print", "after:UVD-SAVED:{_path}"};
        args.append(qtArgs(splitArguments(request.options.extra)));
        args.append({"--", request.url});
        stage("Downloading gallery");
        requireSuccess(process(args, [&](const QByteArray& line, bool error) {
            if (!error && line.startsWith("UVD-SAVED:")) {
                const auto path = QString::fromUtf8(line.sliced(10));
                if (QFileInfo(path).isAbsolute() && QFileInfo(path).isFile()) saved(path);
            } else log(line, error);
        }));
        return;
    }

    const auto ffmpeg = QDir(request.tools).filePath(toolExe(Tool::Ffmpeg));
    if (request.mode >= Mode::TwitchVideo && request.mode <= Mode::TwitchChatVideo) {
        const auto target = twitchTarget(request.url.toStdString());
        if (!target) throw Failure{"Enter a Twitch VOD, highlight, or clip link."};
        if (request.mode != Mode::TwitchChat && !QFileInfo(ffmpeg).isFile()) {
            throw Failure{"Install FFmpeg from Tools, then retry."};
        }
        const auto folder = outputFolder("Twitch");
        const QTemporaryDir temporary(QDir(folder).filePath(".uvd-XXXXXX"));
        if (!temporary.isValid()) throw Failure{"Could not create a temporary Twitch download folder."};
        const auto label = QString(target->clip ? "clip-" : "vod-") + QString::fromStdString(target->id);
        const auto link = QString::fromStdString(target->url());
        const auto publish = [&](const QString& name) {
            checkStop(stop);
            const auto source = temporary.filePath(name);
            const QFileInfo info(source);
            if (!info.isFile() || info.size() == 0) throw Failure{"TwitchDownloader did not produce an output file."};
            auto final = QDir(folder).filePath(name);
            for (int copy = 2; !QFile::rename(source, final); ++copy) {
                if (!QFileInfo::exists(final)) throw Failure{QString("Could not publish %1.").arg(final)};
                final = QDir(folder).filePath(QString("%1 (%2).%3").arg(info.completeBaseName()).arg(copy).arg(info.suffix()));
            }
            saved(final);
            return final;
        };
        if (request.mode == Mode::TwitchVideo) {
            stage("Downloading Twitch video");
            const auto name = label + ".mp4";
            requireSuccess(process({target->clip ? "clipdownload" : "videodownload", "--id", link, "--output",
                temporary.filePath(name), "--ffmpeg-path", ffmpeg, "--temp-path", temporary.path()}, log));
            publish(name);
            return;
        }
        stage("Downloading Twitch chat");
        const auto archiveName = label + "-chat.json";
        requireSuccess(process({"chatdownload", "--id", link, "--output", temporary.filePath(archiveName)}, log));
        const auto archive = publish(archiveName);
        if (request.mode == Mode::TwitchChatVideo) {
            stage("Rendering Twitch chat");
            const auto name = label + "-chat.mp4";
            requireSuccess(process({"chatrender", "--input", archive, "--output", temporary.filePath(name),
                "--ffmpeg-path", ffmpeg, "--temp-path", temporary.path()}, log));
            publish(name);
        }
        return;
    }

    const auto deno = QDir(request.tools).filePath(toolExe(Tool::Deno));
    auto options = request.options;
    options.directory = outputFolder({}).toStdString();
    const auto args = ytArguments(options, request.mode, request.url.toStdString(),
        QFileInfo(ffmpeg).isFile() ? request.tools.toStdString() : std::string{},
        QFileInfo(deno).isFile() ? deno.toStdString() : std::string{});
    stage("Starting yt-dlp");
    requireSuccess(process(qtArgs(args), [&](const QByteArray& line, bool error) {
        const auto accepted = parseLine(std::string_view(line.constData(), static_cast<size_t>(line.size())), error,
            [&](const uvd_event& event) {
                auto text = QString::fromUtf8(event.text, static_cast<qsizetype>(event.length));
                if (event.kind == UVD_LOG && event.error) lastError = text;
                Update data{event.kind, std::move(text), event.error != 0};
                data.downloaded = event.downloaded;
                data.total = event.total;
                data.speed = event.speed;
                data.eta = event.eta;
                data.index = event.index;
                data.count = event.count;
                update(std::move(data));
            });
        if (!accepted) log(line, error);
    }));
}

QList<Book> library(const QString& executable, bool refresh, std::stop_token stop)
{
    requireLibation(executable);
    const QTemporaryDir temporary;
    if (!temporary.isValid()) throw Failure{"Could not create a temporary folder for the Audible library."};
    const auto path = temporary.filePath("library.json");
    const auto run = [&](const QStringList& args) {
        QString detail;
        const int exit = runProcess(executable, {}, args, [&](const QByteArray& line, bool error) {
            if (error) detail = QString::fromUtf8(line);
        }, stop);
        if (exit != 0) throw Failure{QString("Libation could not %1. Check sign-in in Libation. %2").arg(args.first(), detail)};
    };
    if (refresh) run({"scan"});
    run({"export", "--path", path, "--json"});
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw Failure{"Libation did not create a library export."};
    const auto json = QJsonDocument::fromJson(file.readAll());
    if (!json.isArray()) throw Failure{"Libation's library export is unreadable."};
    QList<Book> books;
    QSet<QString> seen;
    for (const auto& row : json.array()) {
        checkStop(stop);
        const auto o = row.toObject();
        Book book{o["AudibleProductId"].toString(), o["Title"].toString(), o["AuthorNames"].toString(), o["BookStatus"].toString()};
        if (validBookId(book.id) && !book.title.isEmpty() && !seen.contains(book.id.toUpper())) {
            seen.insert(book.id.toUpper());
            books.append(std::move(book));
        }
    }
    std::ranges::sort(books, [](const Book& a, const Book& b) { return a.title.compare(b.title, Qt::CaseInsensitive) < 0; });
    return books;
}

QString booksFolder(const QString& executable, std::stop_token stop)
{
    requireLibation(executable);
    QString folder;
    const auto exit = runProcess(executable, {}, {"get-setting", "Books"}, [&](const QByteArray& line, bool error) {
        if (!error && line.startsWith("Books=")) folder = QString::fromUtf8(line.sliced(6)).trimmed();
    }, stop);
    if (exit != 0 || folder.isEmpty()) throw Failure{"Could not read the Books folder. Check Libation’s settings."};
    return folder;
}
}
