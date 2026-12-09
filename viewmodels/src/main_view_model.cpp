#include <universalvideodownloader/main_view_model.hpp>
#include <universalvideodownloader/version.hpp>

#include <QJsonDocument>

namespace universalvideodownloader {

TableModel::TableModel(QStringList headings, int checkColumn) : headings_(std::move(headings)), checkColumn_(checkColumn) {}
int TableModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(rows_.size()); }
int TableModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(headings_.size()); }
QVariant TableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole) return headings_.value(section);
    return {};
}

QVariant TableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) return {};
    if (role == Qt::DisplayRole || role == Qt::ToolTipRole) return cell(index.row(), index.column());
    if (role == Qt::CheckStateRole && index.column() == checkColumn_) return checked(index.row()) ? Qt::Checked : Qt::Unchecked;
    return {};
}

Qt::ItemFlags TableModel::flags(const QModelIndex& index) const
{
    auto flags = QAbstractTableModel::flags(index);
    if (index.isValid() && index.column() == checkColumn_) flags |= Qt::ItemIsUserCheckable;
    return flags;
}

bool TableModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (!index.isValid() || index.column() != checkColumn_ || role != Qt::CheckStateRole) return false;
    checks_[index.row()] = value.toInt() == Qt::Checked;
    emit dataChanged(index, index, {Qt::CheckStateRole});
    return true;
}

void TableModel::append(QList<QStringList> rows)
{
    if (rows.isEmpty()) return;
    const int first = rowCount();
    beginInsertRows({}, first, first + static_cast<int>(rows.size()) - 1);
    if (checkColumn_ >= 0) checks_.append(QList<bool>(rows.size(), true));
    rows_.append(std::move(rows));
    endInsertRows();
}

void TableModel::replace(QList<QStringList> rows)
{
    beginResetModel();
    rows_ = std::move(rows);
    if (checkColumn_ >= 0) checks_ = QList<bool>(rows_.size(), true);
    endResetModel();
}

void TableModel::update(int row, QStringList cells)
{
    if (row < 0 || row >= rowCount() || cells == rows_[row]) return;
    rows_[row] = std::move(cells);
    emit dataChanged(index(row, 0), index(row, columnCount() - 1));
}

void TableModel::remove(int row)
{
    if (row < 0 || row >= rowCount()) return;
    beginRemoveRows({}, row, row);
    rows_.removeAt(row);
    if (checkColumn_ >= 0) checks_.removeAt(row);
    endRemoveRows();
}
bool TableModel::checked(int row) const { return checks_.value(row); }
QString TableModel::cell(int row, int column) const { return row >= 0 && row < rowCount() ? rows_[row].value(column) : QString{}; }

MainViewModel::MainViewModel(QObject* parent) : QObject(parent)
{
    writes_.setMaxThreadCount(1);
    tasks_.setMaxThreadCount(12);
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(180);
    connect(&saveTimer_, &QTimer::timeout, this, &MainViewModel::queueSnapshot);
    for (int i = 0; i < toolCount; ++i) tools.append({{toolName(static_cast<Tool>(i)), "—", "—", {}}});
}

MainViewModel::~MainViewModel()
{
    closing_ = true;
    lifetime_.request_stop();
    for (auto& job : queue_) job.stop.request_stop();
    if (saveTimer_.isActive()) queueSnapshot();
    tasks_.clear();
    tasks_.waitForDone();
    writes_.waitForDone();
}

QString MainViewModel::applicationVersion() { return QString::fromLatin1(version()); }
void MainViewModel::post(std::function<void()> action) { QMetaObject::invokeMethod(this, std::move(action), Qt::QueuedConnection); }

void MainViewModel::start()
{
    if (started_) return;
    started_ = true;
    tasks_.start([this] {
        try {
            auto state = loadState();
            post([this, state = std::move(state)] {
                paths_ = state.paths;
                settings_ = state.settings;
                legacyAppearance_ = state.legacyAppearance;
                queueWritable_ = state.queueWritable;
                ready_ = true;
                running_ = state.queue.isEmpty() && settings_["startQueueAutomatically"].toBool();
                QList<QStringList> cells;
                for (const auto& value : state.queue) {
                    const auto entry = value.toObject();
                    auto& job = queue_.emplaceBack();
                    job.id = nextId_++;
                    job.url = entry["url"].toString();
                    job.title = entry["title"].toString();
                    job.error = entry["error"].toString();
                    job.mode = readMode(entry["mode"].toString("Video").toStdString()).value_or(Mode::Video);
                    const auto saved = entry["state"].toString();
                    job.status = saved == "Failed" ? Status::Failed : saved == "Canceled" ? Status::Cancelled : Status::Paused;
                    rowById_[job.id] = static_cast<int>(cells.size());
                    cells.append({job.title.isEmpty() ? job.url : job.title, QString::fromLatin1(modeName(job.mode)),
                        job.status == Status::Failed ? "Failed" : job.status == Status::Cancelled ? "Cancelled" : "Paused", {}, {}, {}});
                }
                jobs.append(std::move(cells));
                toolRequests_.push_back({{}, false, true});
                if (!state.warning.isEmpty()) emit notice(state.warning);
                else if (!queue_.isEmpty()) emit notice(QString("Restored %1 unfinished downloads. Start the queue to resume.").arg(queue_.size()));
                emit initialized();
                emit queueChanged();
                if (settings_["watchClipboard"].toBool()) readClipboard();
                pump();
            });
        } catch (const Failure& error) {
            post([this, message = error.message] { emit notice(message); });
        }
    });
}

void MainViewModel::changeSetting(const QString& key, QJsonValue value)
{
    if (!ready_ || value == settings_.value(key)) return;
    if (key == "outputDirectory" && value.toString().trimmed().isEmpty()) value = paths_.output;
    if (key == "outputTemplate" && value.toString().trimmed().isEmpty()) value = "%(title)s [%(id)s].%(ext)s";
    settings_[key] = value;
    const auto settings = settings_;
    const auto paths = paths_;
    writes_.start([this, paths, settings] {
        try { saveSettings(paths, settings); }
        catch (const Failure& error) { post([this, message = error.message] { emit notice(message); }); }
    });
    if (key == "toolsDirectory" || key == "ytDlpChannel" || key == "libationDirectory") {
        triedMissingTools_ = false;
        requestTools();
    }
    if (key == "watchClipboard" && value.toBool()) readClipboard();
    emit queueChanged();
    pump();
}

Mode MainViewModel::defaultMode() const { return settings_["defaultMode"].toString() == "Audio" ? Mode::Audio : Mode::Video; }

void MainViewModel::queueSave()
{
    if (queueWritable_ && ready_ && !closing_) saveTimer_.start();
}

void MainViewModel::queueSnapshot()
{
    if (!queueWritable_ || !ready_) return;
    QList<QJsonObject> data;
    for (const auto& job : queue_) {
        if (job.status == Status::Completed) continue;
        data.append(QJsonObject{{"url", job.url}, {"mode", QString::fromLatin1(modeName(job.mode))}, {"title", job.title},
            {"state", job.status == Status::Failed ? "Failed" : job.status == Status::Cancelled ? "Canceled" : "Queued"}, {"error", job.error}});
    }
    const auto paths = paths_;
    writes_.start([this, paths, data = std::move(data)] {
        QJsonArray payload;
        for (const auto& entry : data) payload.append(entry);
        try { saveQueue(paths, QJsonDocument(payload).toJson(QJsonDocument::Compact)); }
        catch (const Failure& error) { post([this, message = error.message] { emit notice(message); }); }
    });
}

}
