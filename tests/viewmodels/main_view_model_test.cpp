#include <universalvideodownloader/main_view_model.hpp>
#include <universalvideodownloader/version.hpp>

#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <chrono>
#include <thread>

using namespace universalvideodownloader;

namespace {
bool waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer clock;
    clock.start();
    while (!predicate() && !clock.hasExpired(5000)) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    return predicate();
}
}

TEST_CASE("Restores Jupiter queue and preferences then persists a paused batch")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    qputenv("UVD_HOME", dir.path().toUtf8());
    const auto queue = dir.filePath("queue.json");
    writeJson(dir.filePath("settings.json"),
        R"({"defaultMode":"Audio","outputDirectory":"D:/My Videos","watchClipboard":false,"concurrency":4,"checkForToolUpdatesOnStartup":false,"installToolUpdatesAutomatically":false})");
    writeJson(queue, R"([{"url":"https://vimeo.com/1","mode":"Gallery","title":"Gallery job"},{"url":"https://vimeo.com/2","mode":"Audio","state":"Failed","error":"Example failure"}])");
    {
        MainViewModel model;
        CHECK(model.applicationVersion().toStdString() == version());
        model.start();
        REQUIRE(waitFor([&] { return model.ready(); }));
        CHECK(model.defaultMode() == Mode::Audio);
        CHECK(model.outputFolder() == "D:/My Videos");
        CHECK(model.settings()["concurrency"].toInt() == 4);
        REQUIRE(model.jobs.rowCount() == 2);
        CHECK(model.jobs.cell(0, 2) == "Paused");
        CHECK(model.jobs.cell(1, 2) == "Failed");
        CHECK(model.jobLog(1).contains("Example failure"));
        model.addText("https://youtu.be/dQw4w9WgXcQ https://youtube.com/watch?v=dQw4w9WgXcQ&si=x", Mode::Video);
        REQUIRE(waitFor([&] { return model.jobs.rowCount() == 3; }));
        CHECK(model.jobs.cell(2, 2) == "Paused");
        model.changeSetting("concurrency", 3);
    }
    auto saved = loadState();
    CHECK(saved.queue.size() == 3);
    CHECK(saved.settings["concurrency"].toInt() == 3);
    CHECK(QFile::exists(dir.filePath("settings.json")));
    qunsetenv("UVD_HOME");
}

TEST_CASE("Retains a unique recovery copy of damaged queue data")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    qputenv("UVD_HOME", dir.path().toUtf8());
    for (int i = 0; i < 2; ++i) {
        writeJson(dir.filePath("queue.json"), "[broken");
        const auto state = loadState();
        CHECK(state.queue.isEmpty());
        CHECK(state.queueWritable);
        CHECK(state.warning.contains("recovery copy"));
    }
    CHECK(QDir(dir.path()).entryList({"queue.json.invalid-*"}, QDir::Files).size() == 2);
    qunsetenv("UVD_HOME");
}

TEST_CASE("Runs a Windows process and captures its stdout")
{
    const auto cmd = qEnvironmentVariable("COMSPEC");
    REQUIRE(QFile::exists(cmd));
    QByteArray output;
    CHECK(runProcess(cmd, {}, {"/d", "/c", "echo downloader-ready"}, [&](const QByteArray& line, bool error) {
        if (!error) output += line;
    }, {}, 5000) == 0);
    CHECK(output == "downloader-ready");
}

TEST_CASE("Cancels a running process promptly")
{
    const auto cmd = qEnvironmentVariable("COMSPEC");
    REQUIRE(QFile::exists(cmd));
    std::stop_source stop;
    std::jthread cancel([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        stop.request_stop();
    });
    CHECK_THROWS_AS(runProcess(cmd, {}, {"/d", "/c", "ping -n 20 127.0.0.1"}, [](auto&, bool) {}, stop.get_token(), 5000), Cancelled);
}

TEST_CASE("Downloads a generated clip and extracts audio over loopback", "[.media]")
{
    const QDir tools(qEnvironmentVariable("UVD_TEST_TOOLS"));
    const auto ytDlp = tools.absoluteFilePath("yt-dlp.exe");
    const auto ffmpeg = tools.absoluteFilePath("ffmpeg.exe");
    const auto ffprobe = tools.absoluteFilePath("ffprobe.exe");
    REQUIRE(QFileInfo::exists(ytDlp));
    REQUIRE(QFileInfo::exists(ffmpeg));
    REQUIRE(QFileInfo::exists(ffprobe));
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const auto ignore = [](const QByteArray&, bool) {};
    REQUIRE(runProcess(ffmpeg, tools.absolutePath(),
        {"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", "color=size=160x90:rate=12",
            "-f", "lavfi", "-i", "sine=frequency=440", "-t", "2", "-c:v", "mpeg4", "-c:a", "aac",
            dir.filePath("input.mp4")}, ignore, {}, 15000) == 0);
    QProcess server;
    server.setWorkingDirectory(dir.path());
    server.setProcessChannelMode(QProcess::MergedChannels);
    server.start(qEnvironmentVariable("UVD_TEST_PYTHON", "python.exe"), {"-u", "-c",
        "from http.server import HTTPServer, SimpleHTTPRequestHandler; server = HTTPServer(('127.0.0.1', 0), SimpleHTTPRequestHandler); print(server.server_port, flush=True); server.serve_forever()"});
    struct StopServer {
        QProcess& process;
        ~StopServer() { process.kill(); process.waitForFinished(3000); }
    } cleanup{server};
    REQUIRE(server.waitForStarted(5000));
    REQUIRE(server.waitForReadyRead(10000));
    bool portOk = false;
    const auto firstLine = server.readLine().trimmed();
    INFO(firstLine.toStdString());
    const auto port = firstLine.toUShort(&portOk);
    REQUIRE(portOk);
    const auto url = QString("http://127.0.0.1:%1/input.mp4").arg(port);
    for (const auto mode : {Mode::Video, Mode::Audio}) {
        DownloadOptions options;
        const auto output = dir.filePath(mode == Mode::Video ? "video" : "audio");
        options.directory = output.toStdString();
        options.audio = "mp3";
        options.metadata = options.thumbnail = false;
        QString path;
        bool progress = false;
        try {
            runDownload({url, output, ytDlp, tools.absolutePath(), mode, options}, [&](Update update) {
                if (update.kind == UVD_FILE) path = update.text;
                progress |= update.kind == UVD_PROGRESS;
            }, {});
        } catch (const Failure& error) {
            FAIL(error.message.toStdString());
        }
        REQUIRE(progress);
        REQUIRE(QFileInfo(path).isFile());
        QByteArray types;
        REQUIRE(runProcess(ffprobe, tools.absolutePath(), {"-v", "error", "-show_entries",
            "stream=codec_type", "-of", "csv=p=0", path},
            [&](const QByteArray& line, bool error) { if (!error) types += line + '\n'; }, {}, 5000) == 0);
        CHECK(types.contains("audio"));
        CHECK(types.contains("video") == (mode == Mode::Video));
    }
}

TEST_CASE("Installs and versions verified upstream assets", "[.network]")
{
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    for (const auto tool : {Tool::YtDlp, Tool::Deno, Tool::Libation}) {
        try {
            const auto release = latestRelease(tool, false, {});
            installTool(dir.path(), tool, release, [](const QString&, qint64, qint64) {}, {});
            CHECK(localVersion(dir.path(), tool, {}) == release.version);
            if (tool == Tool::Libation) {
                const auto executable = libationExecutable({}, dir.path());
                REQUIRE(QFileInfo(executable).isFile());
                QByteArray help;
                CHECK(runProcess(executable, {}, {"--help"}, [&](const QByteArray& line, bool) {
                    help += line + '\n';
                }, {}, 15000) == 0);
                CHECK(help.contains("liberate"));
                CHECK(help.contains("scan"));
                CHECK(help.contains("export"));
            }
        } catch (const Failure& error) {
            FAIL(error.message.toStdString());
        }
    }
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    return Catch::Session().run(argc, argv);
}
