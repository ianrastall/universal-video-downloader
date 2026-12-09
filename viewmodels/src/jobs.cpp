#include <universalvideodownloader/main_view_model.hpp>

#include <QDir>
#include <QElapsedTimer>

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace universalvideodownloader {
namespace {

QString modeText(Mode mode)
{
    static const QStringList captions{"Video", "Audio", "Gallery", "Twitch video", "Twitch chat", "Twitch chat video", "Audiobook"};
    return captions[static_cast<int>(mode)];
}

QString rateText(double value)
{
    if (!std::isfinite(value) || value <= 0) return {};
    return value >= 1024 * 1024 ? QString("%1 MiB/s").arg(value / (1024 * 1024), 0, 'f', 1)
        : QString("%1 KiB/s").arg(value / 1024, 0, 'f', 1);
}

QString etaText(double value)
{
    if (!std::isfinite(value) || value < 0 || value > 86400000) return {};
    const auto seconds = static_cast<int>(value);
    return seconds >= 60 ? QString("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'))
        : QString("%1 s").arg(seconds);
}

}

void MainViewModel::setRunning(bool running)
{
    if (!ready_) return;
    running_ = running;
    for (int i = 0; i < queue_.size(); ++i) {
        auto& job = queue_[i];
        if ((running && job.status == Status::Paused) || (!running && job.status == Status::Queued)) {
            job.status = running ? Status::Queued : Status::Paused;
            refreshJob(i);
        }
    }
    emit queueChanged();
    pump();
}

void MainViewModel::enqueue(const QStringList& urls, Mode mode, const QStringList& titles)
{
    std::unordered_set<std::string> unique;
    for (const auto& job : queue_) {
        if (job.status == Status::Queued || job.status == Status::Paused || isActive(job)) {
            unique.insert(linkKey(job.url.toStdString(), job.mode));
        }
    }
    QList<QStringList> added;
    int invalid = 0;
    for (qsizetype i = 0; i < urls.size(); ++i) {
        const auto& url = urls[i];
        if (mode >= Mode::TwitchVideo && mode <= Mode::TwitchChatVideo && !twitchTarget(url.toStdString())) {
            ++invalid;
            continue;
        }
        if (!unique.insert(linkKey(url.toStdString(), mode)).second) continue;
        auto& job = queue_.emplaceBack();
        job.id = nextId_++;
        rowById_[job.id] = static_cast<int>(queue_.size()) - 1;
        job.title = titles.value(i);
        job.url = url;
        job.mode = mode;
        job.status = running_ ? Status::Queued : Status::Paused;
        added.append({job.title.isEmpty() ? url : job.title, modeText(mode), running_ ? "Queued" : "Paused", {}, {}, {}});
    }
    const auto duplicates = urls.size() - added.size() - invalid;
    auto message = urls.isEmpty() ? QString("No download links found.") : QString("Added %1 downloads.").arg(added.size());
    if (duplicates) message += QString(" %1 already queued.").arg(duplicates);
    if (invalid) message += QString(" %1 links are not Twitch VODs, highlights, or clips.").arg(invalid);
    emit notice(message);
    jobs.append(std::move(added));
    queueSave();
    emit queueChanged();
    pump();
}

bool MainViewModel::isActive(const Job& job) const { return job.status == Status::Running || job.status == Status::Cancelling; }
int MainViewModel::indexOf(quint64 id) const
{
    const auto found = rowById_.find(id);
    return found == rowById_.end() ? -1 : found->second;
}
QString MainViewModel::jobUrl(int row) const { return row >= 0 && row < queue_.size() ? queue_[row].url : QString{}; }
QString MainViewModel::jobFile(int row) const { return row >= 0 && row < queue_.size() ? queue_[row].file : QString{}; }
QString MainViewModel::jobLog(int row) const
{
    if (row < 0 || row >= queue_.size()) return {};
    const auto& job = queue_[row];
    return job.error.isEmpty() ? job.log : job.error + "\n\n" + job.log;
}
QString MainViewModel::outputFolder() const { return settings_["outputDirectory"].toString(); }

void MainViewModel::refreshJob(int row)
{
    static const QStringList states{"Queued", "Running", "Cancelling", "Completed", "Cancelled", "Failed", "Paused"};
    const auto& job = queue_[row];
    auto progress = job.phase;
    if (isActive(job) && std::isfinite(job.done) && std::isfinite(job.total) && job.total > 0) {
        progress = QString("%1%").arg(std::clamp(job.done / job.total * 100, 0.0, 100.0), 0, 'f', 1);
        if (job.streams > 1 && job.stream > 0) progress += QString(" · Stream %1/%2").arg(job.stream).arg(job.streams);
    }
    if (isActive(job) && job.items > 1) progress += QString(" · Item %1/%2").arg(job.item).arg(job.items);
    jobs.update(row, {job.title.isEmpty() ? job.url : job.title, modeText(job.mode), states[static_cast<int>(job.status)],
        progress, isActive(job) ? rateText(job.speed) : QString{}, isActive(job) ? etaText(job.eta) : QString{}});
}

void MainViewModel::retry(int row)
{
    if (row < 0 || row >= queue_.size()) return;
    auto& job = queue_[row];
    if (job.status != Status::Failed && job.status != Status::Cancelled) return;
    job.status = running_ ? Status::Queued : Status::Paused;
    job.phase.clear();
    job.error.clear();
    refreshJob(row);
    queueSave();
    emit queueChanged();
    pump();
}

void MainViewModel::retryFailed()
{
    for (int row = 0; row < queue_.size(); ++row) {
        if (queue_[row].status == Status::Failed) retry(row);
    }
}

void MainViewModel::cancel(int row)
{
    if (row < 0 || row >= queue_.size()) return;
    auto& job = queue_[row];
    if (job.status == Status::Running) {
        job.status = Status::Cancelling;
        job.stop.request_stop();
    } else if (job.status == Status::Paused || job.status == Status::Queued) {
        job.status = Status::Cancelled;
        queueSave();
    }
    refreshJob(row);
    emit queueChanged();
}

void MainViewModel::remove(int row)
{
    if (row < 0 || row >= queue_.size() || isActive(queue_[row])) return;
    rowById_.erase(queue_[row].id);
    queue_.removeAt(row);
    for (int i = row; i < queue_.size(); ++i) rowById_[queue_[i].id] = i;
    jobs.remove(row);
    queueSave();
    emit queueChanged();
}

void MainViewModel::clearFinished()
{
    for (int row = static_cast<int>(queue_.size()) - 1; row >= 0; --row) {
        if (queue_[row].status == Status::Completed || queue_[row].status == Status::Cancelled) remove(row);
    }
}

void MainViewModel::pump()
{
    if (!ready_ || closing_ || toolsBusy_) return;
    if (!toolRequests_.empty()) {
        if (!active_ && !audibleBusy_) {
            const auto request = toolRequests_.front();
            toolRequests_.pop_front();
            beginTools(request);
        }
        return;
    }
    if (!running_) return;
    const int maximum = settings_["concurrency"].toInt(2);
    for (int row = 0; row < queue_.size() && active_ < maximum; ++row) {
        auto& job = queue_[row];
        if (job.status != Status::Queued || (job.mode == Mode::Audiobook && (audibleBusy_ || activeBooks_))) continue;
        if ((job.mode == Mode::Video || job.mode == Mode::Audio) && toolState_[0].local.isEmpty()
            && !triedMissingTools_ && settings_["installToolUpdatesAutomatically"].toBool()) {
            triedMissingTools_ = true;
            toolRequests_.push_back({{}, false, false, true});
            pump();
            return;
        }
        startJob(row);
    }
}

void MainViewModel::startJob(int row)
{
    auto& job = queue_[row];
    job.stop = std::stop_source{};
    job.status = Status::Running;
    job.phase = "Starting";
    job.error.clear();
    job.log.clear();
    job.done = job.total = job.speed = 0;
    job.eta = -1;
    job.stream = job.streams = job.item = job.items = 0;
    ++active_;
    if (job.mode == Mode::Audiobook) ++activeBooks_;
    refreshJob(row);
    emit queueChanged();
    const auto id = job.id;
    const auto url = job.url;
    const auto mode = job.mode;
    const auto settings = settings_;
    const auto paths = paths_;
    const auto token = job.stop.get_token();
    tasks_.start([this, id, url, mode, settings, paths, token] {
        QList<Update> batch;
        QElapsedTimer clock;
        clock.start();
        const auto publish = [&] {
            if (batch.isEmpty()) return;
            post([this, id, updates = std::exchange(batch, {})] { applyUpdates(id, updates); });
            clock.restart();
        };
        QString failure;
        bool cancelled = false;
        try {
            const auto directory = toolsDirectory(paths, settings);
            const auto tool = mode == Mode::Gallery ? Tool::GalleryDl
                : mode >= Mode::TwitchVideo && mode <= Mode::TwitchChatVideo ? Tool::TwitchDownloader : Tool::YtDlp;
            const auto executable = mode == Mode::Audiobook ? libationExecutable(settings, directory) : QDir(directory).absoluteFilePath(toolExe(tool));
            runDownload({url, settings["outputDirectory"].toString(), executable, directory, mode, downloadOptions(settings)},
                [&](Update update) {
                    if (!batch.isEmpty() && batch.back().kind == UVD_PROGRESS && update.kind == UVD_PROGRESS) batch.back() = std::move(update);
                    else batch.append(std::move(update));
                    if (batch.size() >= 64 || clock.hasExpired(100) || batch.back().kind == UVD_FILE) publish();
                }, token);
        } catch (const Failure& error) { failure = error.message; }
        catch (const Cancelled&) { cancelled = true; }
        publish();
        post([this, id, failure, cancelled] { completeJob(id, failure, cancelled); });
    });
}

void MainViewModel::completeJob(quint64 id, QString error, bool cancelled)
{
    const int row = indexOf(id);
    if (row < 0) return;
    auto& job = queue_[row];
    --active_;
    if (job.mode == Mode::Audiobook) --activeBooks_;
    job.status = cancelled || job.status == Status::Cancelling ? Status::Cancelled : error.isEmpty() ? Status::Completed : Status::Failed;
    job.error = std::move(error);
    job.phase.clear();
    if (job.status == Status::Failed) emit notice(job.error);
    else if (job.status == Status::Completed) emit notice(QString("Completed %1.").arg(job.title.isEmpty() ? modeText(job.mode) : job.title));
    refreshJob(row);
    queueSave();
    emit logChanged(row);
    emit queueChanged();
    pump();
}

void MainViewModel::applyUpdates(quint64 id, const QList<Update>& updates)
{
    const auto row = indexOf(id);
    if (row < 0) return;
    auto& job = queue_[row];
    for (const auto& update : updates) {
        switch (update.kind) {
        case UVD_PROGRESS:
            job.done = update.downloaded; job.total = update.total; job.speed = update.speed; job.eta = update.eta; break;
        case UVD_TITLE: job.title = update.text; break;
        case UVD_FILE: job.file = update.text; break;
        case UVD_STREAMS: job.streams = update.count; job.stream = 0; break;
        case UVD_DESTINATION: ++job.stream; break;
        case UVD_PLAYLIST: job.item = update.index; job.items = update.count; break;
        case UVD_STAGE:
            job.phase = update.text; job.total = job.speed = 0; job.eta = -1; break;
        case UVD_LOG:
            job.log += update.text + '\n';
            if (job.log.size() > 96 * 1024) job.log.remove(0, job.log.size() - 64 * 1024);
            break;
        }
    }
    refreshJob(row);
    emit logChanged(row);
}

}

void universalvideodownloader::MainViewModel::revealJobFile(int row)
{
    const auto file = jobFile(row);
    if (file.isEmpty()) return;
    tasks_.start([this, file] {
        if (!revealFile(file)) post([this] { emit notice("Could not show the downloaded file in its folder."); });
    });
}
