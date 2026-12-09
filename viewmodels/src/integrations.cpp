#include <universalvideodownloader/main_view_model.hpp>

#include <QDir>

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace universalvideodownloader {
namespace {

QStringList qtLinks(const QString& text)
{
    QStringList result;
    for (const auto& url : links(text.toStdString())) result.append(QString::fromStdString(url));
    return result;
}

QStringList clipboardUrls(const QList<ClipboardData>& entries, const QJsonObject& settings, bool direct)
{
    Strings extra;
    for (const auto& entry : settings["extraSites"].toArray()) extra.push_back(entry.toString().toStdString());
    const bool any = settings["linkFilter"].toString() == "AnyLink";
    QStringList results;
    std::unordered_set<std::string> seen;
    for (const auto& entry : entries) {
        for (const auto& link : links(entry.text.toStdString(), entry.html.toStdString())) {
            if ((direct || clipboardLink(link, any, extra)) && seen.insert(linkKey(link)).second) {
                results.append(QString::fromStdString(link));
            }
        }
    }
    return results;
}

}

void MainViewModel::addText(QString text, Mode mode)
{
    if (!ready_) return;
    tasks_.start([this, text = std::move(text), mode] {
        auto urls = qtLinks(text);
        post([this, urls = std::move(urls), mode] { enqueue(urls, mode); });
    });
}

void MainViewModel::importFiles(QStringList files, Mode mode)
{
    if (!ready_) return;
    tasks_.start([this, files = std::move(files), mode] {
        QStringList urls, errors;
        for (const auto& file : files) {
            if (stop().stop_requested()) return;
            try { urls.append(qtLinks(importText(file))); }
            catch (const Failure& error) { errors.append(error.message); }
        }
        post([this, urls = std::move(urls), errors = std::move(errors), mode] {
            enqueue(urls, mode);
            if (!errors.isEmpty()) emit notice(errors.join('\n'));
        });
    });
}

void MainViewModel::readClipboard(bool direct, Mode mode, bool history)
{
    if (!ready_ || (!direct && !history && !settings_["watchClipboard"].toBool())) return;
    const bool watch = !direct && !history;
    if (watch && watchedReadPending_) { watchedReadAgain_ = true; return; }
    if (watch) watchedReadPending_ = true;
    const auto settings = settings_;
    tasks_.start([this, direct, mode, history, watch, settings] {
        QStringList urls;
        QString error;
        try {
            const auto entries = history ? clipboardHistory(stop()) : QList<ClipboardData>{currentClipboard(stop())};
            urls = clipboardUrls(entries, settings, direct);
        } catch (const Failure& failure) { error = failure.message; }
        catch (const Cancelled&) { return; }
        post([this, direct, mode, history, watch, error, urls = std::move(urls)] {
            if (watch) watchedReadPending_ = false;
            if (!error.isEmpty()) emit notice(error);
            else if ((!watch || settings_["watchClipboard"].toBool()) && (!urls.isEmpty() || direct)) ingest(urls, direct, mode);
            if (history && error.isEmpty() && urls.isEmpty()) emit notice("No matching links in clipboard history.");
            if (watch && std::exchange(watchedReadAgain_, false)) readClipboard();
        });
    });
}

void MainViewModel::ingest(const QStringList& urls, bool direct, Mode mode)
{
    if (direct) { enqueue(urls, mode); return; }
    if (settings_["autoQueueClipboardLinks"].toBool()) { enqueue(urls, defaultMode()); return; }
    std::unordered_set<std::string> seen;
    for (int row = 0; row < clipboard.rowCount(); ++row) seen.insert(linkKey(clipboard.cell(row, 0).toStdString()));
    for (const auto& job : queue_) {
        if (job.status == Status::Paused || job.status == Status::Queued || isActive(job)) seen.insert(linkKey(job.url.toStdString()));
    }
    QList<QStringList> added;
    for (const auto& url : urls) {
        if (seen.insert(linkKey(url.toStdString())).second) added.append(QStringList{url});
    }
    if (added.isEmpty()) return;
    emit notice(QString("Collected %1 clipboard links.").arg(added.size()));
    clipboard.append(std::move(added));
}

void MainViewModel::queueClipboard(Mode mode)
{
    QStringList urls;
    QModelIndexList selection;
    for (int row = 0; row < clipboard.rowCount(); ++row) {
        if (clipboard.checked(row)) {
            urls.append(clipboard.cell(row, 0));
            selection.append(clipboard.index(row, 0));
        }
    }
    if (!selection.isEmpty()) {
        enqueue(urls, mode);
        removeClipboardRows(std::move(selection));
    }
}

void MainViewModel::removeClipboardRows(QModelIndexList selection)
{
    std::ranges::sort(selection, [](const QModelIndex& a, const QModelIndex& b) { return a.row() > b.row(); });
    for (const auto& row : selection) clipboard.remove(row.row());
}
void MainViewModel::clearClipboard() { clipboard.replace({}); }

void MainViewModel::requestTools(std::optional<Tool> selected, bool install)
{
    if (!ready_) return;
    const ToolRequest request{selected, install};
    if (std::ranges::none_of(toolRequests_, [&](const auto& prior) { return prior.tool == selected && prior.install == install; })) {
        toolRequests_.push_back(request);
    }
    if (active_ || audibleBusy_) emit toolActivity("Waiting for running downloads or Libation", 0, 0);
    pump();
}

void MainViewModel::refreshTool(Tool tool)
{
    const auto i = static_cast<int>(tool);
    const auto& entry = toolState_[i];
    tools.update(i, {toolName(tool), entry.local.isEmpty() ? "Missing" : entry.local,
        entry.available.isEmpty() ? "—" : entry.available, entry.status});
}

void MainViewModel::beginTools(ToolRequest request)
{
    toolsBusy_ = true;
    const auto settings = settings_;
    const auto paths = paths_;
    emit toolActivity("Checking tools", 0, 0);
    tasks_.start([this, request, settings, paths] {
        const auto directory = toolsDirectory(paths, settings);
        for (int i = 0; i < toolCount; ++i) {
            const auto tool = static_cast<Tool>(i);
            if (request.tool && *request.tool != tool) continue;
            ToolState state;
            try {
                state.local = localVersion(directory, tool, stop());
                const bool required = i < 3;
                const bool autoInstall = settings["installToolUpdatesAutomatically"].toBool();
                const bool startupCheck = settings["checkForToolUpdatesOnStartup"].toBool();
                const bool check = request.missingOnly ? required && state.local.isEmpty() :
                    !request.startup || (required && (startupCheck || (autoInstall && state.local.isEmpty())));
                if (check) {
                    post([this, tool] { emit toolActivity("Checking " + toolName(tool), 0, 0); });
                    const auto release = latestRelease(tool, settings["ytDlpChannel"].toString() == "Nightly", stop());
                    state.available = release.version;
                    if (state.local != state.available && (request.install || request.missingOnly || (request.startup && autoInstall))) {
                        installTool(directory, tool, release, [this, tool](const QString& phase, qint64 done, qint64 total) {
                            post([this, tool, phase, done, total] { emit toolActivity(toolName(tool) + " · " + phase, done, total); });
                        }, stop());
                        state.local = release.version;
                        state.status = "Installed";
                    } else if (state.local == state.available) state.status = "Up to date";
                    else state.status = state.local.isEmpty() ? "Install available" : "Update available";
                }
            } catch (const Failure& error) { state.status = error.message; }
            catch (const Cancelled&) { break; }
            if (tool == Tool::Libation && state.local.isEmpty() && !libationExecutable(settings, directory).isEmpty()) {
                state.local = "External copy";
                if (state.status.isEmpty()) state.status = "Using installed Libation";
            }
            post([this, i, tool, state] {
                toolState_[i] = state;
                refreshTool(tool);
            });
        }
        post([this, request] {
            toolsBusy_ = false;
            if (request.startup && settings_["installToolUpdatesAutomatically"].toBool()) triedMissingTools_ = true;
            emit toolActivity({}, 0, 0);
            if (!request.startup) emit notice("Tool check finished. See Tools for each result.");
            pump();
        });
    });
}

void MainViewModel::openToolsFolder()
{
    if (!ready_) return;
    const auto settings = settings_;
    const auto paths = paths_;
    tasks_.start([this, paths, settings] {
        const auto folder = toolsDirectory(paths, settings);
        const auto made = QDir().mkpath(folder);
        post([this, folder, made] {
            if (made) emit openFolder(folder);
            else emit notice("Could not open the tools folder.");
        });
    });
}

void MainViewModel::beginLibrary(bool refresh, bool folderOnly)
{
    if (toolsBusy_) {
        emit notice("Wait for tool maintenance to finish.");
        return;
    }
    if (!ready_ || audibleBusy_ || activeBooks_) {
        emit notice("Wait for the current Libation operation to finish.");
        return;
    }
    audibleBusy_ = true;
    emit libraryActivity(folderOnly ? "Finding Books folder" : refresh ? "Refreshing Audible library" : "Loading Audible library");
    const auto settings = settings_;
    const auto paths = paths_;
    tasks_.start([this, paths, settings, folderOnly, refresh] {
        QString folder, error;
        QList<Book> books;
        QList<QStringList> rows;
        try {
            const auto executable = libationExecutable(settings, toolsDirectory(paths, settings));
            if (folderOnly) folder = booksFolder(executable, stop());
            else {
                books = library(executable, refresh, stop());
                for (const auto& book : books) rows.append({book.title, book.authors, book.status});
            }
        } catch (const Failure& failure) { error = failure.message; }
        catch (const Cancelled&) { return; }
        post([this, folder, error, rows = std::move(rows), books = std::move(books), folderOnly]() mutable {
            audibleBusy_ = false;
            emit libraryActivity(error);
            if (!error.isEmpty()) emit notice(error);
            else if (folderOnly) emit openFolder(folder);
            else {
                titles_ = std::move(books);
                audible.replace(std::move(rows));
                emit notice(QString("Loaded %1 Audible titles.").arg(titles_.size()));
            }
            pump();
        });
    });
}

void MainViewModel::loadLibrary(bool refresh) { beginLibrary(refresh, false); }
void MainViewModel::openBooksFolder() { beginLibrary(false, true); }

void MainViewModel::openLibation()
{
    if (!ready_) return;
    if (toolsBusy_) {
        emit notice("Wait for tool maintenance to finish.");
        return;
    }
    const auto settings = settings_;
    const auto paths = paths_;
    tasks_.start([this, settings, paths] {
        try { launchLibation(libationExecutable(settings, toolsDirectory(paths, settings))); }
        catch (const Failure& error) { post([this, message = error.message] { emit notice(message); }); }
    });
}

void MainViewModel::queueBooks(const QModelIndexList& selection)
{
    QStringList urls, titles;
    for (const auto& row : selection) {
        if (row.row() >= 0 && row.row() < titles_.size()) {
            const auto& book = titles_[row.row()];
            urls.append("https://www.audible.com/pd/" + book.id);
            titles.append(book.title);
        }
    }
    if (!urls.isEmpty()) enqueue(urls, Mode::Audiobook, titles);
}

}
