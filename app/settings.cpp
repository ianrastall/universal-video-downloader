#include "main_window.hpp"

#include <universalvideodownloader/main_view_model.hpp>
#include <titania/settings_window.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace universalvideodownloader::ui {

void MainWindow::showSettings()
{
    if (settings_) {
        settings_->present();
        return;
    }
    settings_ = new titania::SettingsWindow(this);
    const auto current = model_.settings();

    const auto text = [&](QVBoxLayout* area, const QString& label, const QString& key,
                          const QString& placeholder = {}, const QString& folderTitle = {}) {
        auto* caption = new QLabel(label);
        auto* line = new QLineEdit;
        line->setText(current.value(key).toString());
        line->setPlaceholderText(placeholder);
        caption->setBuddy(line);
        area->addWidget(caption);
        auto* row = new QHBoxLayout;
        row->setSpacing(8);
        row->addWidget(line, 1);
        area->addLayout(row);
        const auto apply = [this, line, key] {
            model_.changeSetting(key, line->text());
            line->setText(model_.settings().value(key).toString());
        };
        connect(line, &QLineEdit::editingFinished, this, apply);
        if (!folderTitle.isEmpty()) {
            auto* choose = new QPushButton("Browse…");
            row->addWidget(choose);
            connect(choose, &QPushButton::clicked, this, [this, line, folderTitle, apply] {
                const auto directory = QFileDialog::getExistingDirectory(settings_, folderTitle, line->text());
                if (!directory.isEmpty()) {
                    line->setText(directory);
                    apply();
                }
            });
        }
    };
    const auto flag = [&](QVBoxLayout* area, const QString& label, const QString& key) {
        auto* control = new QCheckBox(label);
        control->setChecked(current.value(key).toBool());
        area->addWidget(control);
        connect(control, &QCheckBox::toggled, this, [this, key](bool checked) { model_.changeSetting(key, checked); });
    };
    const auto choice = [&](QVBoxLayout* area, const QString& label, const QString& key,
                            std::initializer_list<std::pair<QString, QJsonValue>> items) {
        auto* combo = new QComboBox;
        auto* caption = new QLabel(label);
        caption->setBuddy(combo);
        area->addWidget(caption);
        area->addWidget(combo);
        for (const auto& [display, value] : items) combo->addItem(display, value.toVariant());
        const int selected = combo->findData(current.value(key).toVariant());
        if (selected >= 0) combo->setCurrentIndex(selected);
        connect(combo, &QComboBox::currentIndexChanged, this, [this, key, combo](int index) {
            model_.changeSetting(key, QJsonValue::fromVariant(combo->itemData(index)));
        });
    };

    auto* downloads = settings_->addSection("Downloads");
    text(downloads, "&Download folder", "outputDirectory", {}, "Choose download folder");
    text(downloads, "File &name template", "outputTemplate", "%(title)s [%(id)s].%(ext)s");
    choice(downloads, "Default &mode", "defaultMode", {{"Video", "Video"}, {"Audio", "Audio"}});
    auto* threads = new QSpinBox;
    auto* threadLabel = new QLabel("&Concurrent downloads");
    threadLabel->setBuddy(threads);
    threads->setRange(1, 8);
    threads->setValue(current.value("concurrency").toInt(2));
    downloads->addWidget(threadLabel);
    downloads->addWidget(threads);
    connect(threads, &QSpinBox::valueChanged, this, [this](int value) { model_.changeSetting("concurrency", value); });
    flag(downloads, "Start new queues automatically", "startQueueAutomatically");
    flag(downloads, "Download only the video from a video-in-playlist link", "singleVideoFromPlaylistLinks");
    flag(downloads, "Keep a download archive in the output folder", "useDownloadArchive");

    auto* formats = settings_->addSection("Formats");
    choice(formats, "Video &container", "container", {{"MKV", "Mkv"}, {"MP4", "Mp4"}, {"Automatic", "Auto"}});
    choice(formats, "Preferred maximum &resolution", "maxHeight",
        {{"Best available", 0}, {"4320p", 4320}, {"2160p", 2160}, {"1440p", 1440},
         {"1080p", 1080}, {"720p", 720}, {"480p", 480}, {"360p", 360}});
    choice(formats, "Audio &format", "audioFormat",
        {{"Best available", "Best"}, {"Opus", "Opus"}, {"M4A", "M4a"}, {"MP3", "Mp3"}, {"FLAC", "Flac"}});
    flag(formats, "Embed metadata", "embedMetadata");
    flag(formats, "Embed thumbnails", "embedThumbnail");
    flag(formats, "Embed subtitles", "embedSubtitles");
    text(formats, "Subtitle &languages", "subtitleLanguages", "en.*");

    auto* connection = settings_->addSection("yt-dlp options");
    text(connection, "Cookies from &browser", "cookiesFromBrowser", "For example, firefox");
    text(connection, "Download &rate limit", "rateLimit", "For example, 5M");
    text(connection, "Extra download &arguments", "extraArguments");

    auto* clipboard = settings_->addSection("Clipboard");
    flag(clipboard, "Watch the Windows clipboard", "watchClipboard");
    flag(clipboard, "Queue matching clipboard links automatically", "autoQueueClipboardLinks");
    choice(clipboard, "Collect &links from", "linkFilter", {{"Known sites", "KnownSites"}, {"Any site", "AnyLink"}});
    auto* domainsLabel = new QLabel("&Additional sites");
    auto* domains = new QLineEdit;
    domains->setPlaceholderText("example.com, other.example.com");
    QStringList existing;
    for (const auto& entry : current.value("extraSites").toArray()) existing.append(entry.toString());
    domains->setText(existing.join(", "));
    domainsLabel->setBuddy(domains);
    clipboard->addWidget(domainsLabel);
    clipboard->addWidget(domains);
    connect(domains, &QLineEdit::editingFinished, this, [this, domains] {
        QStringList sites;
        for (const auto& entry : domains->text().split(',')) {
            const auto domain = entry.trimmed();
            if (!domain.isEmpty() && !sites.contains(domain, Qt::CaseInsensitive)) sites.append(domain);
        }
        model_.changeSetting("extraSites", QJsonArray::fromStringList(sites));
    });

    auto* tools = settings_->addSection("Tools");
    text(tools, "&Tools folder", "toolsDirectory", "Automatic", "Choose tools folder");
    text(tools, "&Libation folder", "libationDirectory", "Use managed or detected Libation", "Choose the folder containing LibationCli.exe");
    choice(tools, "yt-dlp release &channel", "ytDlpChannel", {{"Stable", "Stable"}, {"Nightly", "Nightly"}});
    flag(tools, "Check for tool updates at startup", "checkForToolUpdatesOnStartup");
    flag(tools, "Install missing tools and updates automatically", "installToolUpdatesAutomatically");

    settings_->present();
}

}
