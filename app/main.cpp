#include "main_window.hpp"

#include <universalvideodownloader/main_view_model.hpp>
#include <titania/application.hpp>

#include <QApplication>
#include <QClipboard>
#include <QCommandLineParser>
#include <QIcon>
#include <QTimer>

#include <Windows.h>
#include <memory>

int main(int argc, char* argv[])
{
    const titania::AppIdentity identity{
        "Universal Video Downloader", "Jupiter.UniversalVideoDownloader",
        universalvideodownloader::MainViewModel::applicationVersion(), "MIT",
    };
    titania::prepareProcess(identity);
    QApplication app(argc, argv);
    titania::initialize(app, identity);
    // The executable resource supplies the shell icon. Qt uses the same artwork on the window.
    app.setWindowIcon(QIcon(":/art/app.ico"));

    QCommandLineParser arguments;
    arguments.addHelpOption();
    arguments.addVersionOption();
    QCommandLineOption smokeTest("smoke-test");
    smokeTest.setFlags(QCommandLineOption::HiddenFromHelp);
    arguments.addOption(smokeTest);
    arguments.process(app);
    const bool smoke = arguments.isSet(smokeTest);
    const auto close = [](void* mutex) { CloseHandle(mutex); };
    std::unique_ptr<void, decltype(close)> instance(nullptr, close);
    if (!smoke) {
        const auto mutex = CreateMutexW(nullptr, FALSE, L"Local\\UniversalVideoDownloader.SingleInstance");
        const auto alreadyRunning = GetLastError() == ERROR_ALREADY_EXISTS;
        if (!mutex) return 1;
        instance.reset(mutex);
        if (alreadyRunning) {
            if (const auto window = FindWindowW(nullptr, L"Universal Video Downloader")) {
                if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
                SetForegroundWindow(window);
            }
            return 0;
        }
    }
    universalvideodownloader::MainViewModel model;
    universalvideodownloader::ui::MainWindow window(model, smoke);
    window.show();
    if (smoke) {
        QTimer::singleShot(0, &app, [&] { app.exit(window.smokeTest() ? 0 : 1); });
    } else {
        QObject::connect(app.clipboard(), &QClipboard::dataChanged, &model, [&] { model.readClipboard(); });
        QTimer::singleShot(0, &model, &universalvideodownloader::MainViewModel::start);
    }
    return app.exec();
}
