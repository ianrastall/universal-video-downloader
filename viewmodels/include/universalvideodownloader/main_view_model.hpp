#pragma once
#include <universalvideodownloader/services.hpp>

#include <QAbstractTableModel>
#include <QThreadPool>
#include <QTimer>

#include <array>
#include <deque>
#include <unordered_map>

namespace universalvideodownloader {

class TableModel final : public QAbstractTableModel {
public:
    explicit TableModel(QStringList headings, int checkColumn = -1);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    void append(QList<QStringList> rows);
    void replace(QList<QStringList> rows);
    void update(int row, QStringList cells);
    void remove(int row);
    bool checked(int row) const;
    QString cell(int row, int column) const;

private:
    QStringList headings_;
    QList<QStringList> rows_;
    QList<bool> checks_;
    int checkColumn_;
};

class MainViewModel final : public QObject {
    Q_OBJECT

public:
    explicit MainViewModel(QObject* parent = nullptr);
    ~MainViewModel() override;
    static QString applicationVersion();
    void start();

    TableModel jobs{{"Title or link", "Mode", "Status", "Progress", "Speed", "Time left"}};
    TableModel clipboard{{"Link"}, 0};
    TableModel tools{{"Tool", "Installed", "Available", "Status"}};
    TableModel audible{{"Title", "Authors", "Status"}};

    QJsonObject settings() const { return settings_; }
    QJsonObject legacyAppearance() const { return legacyAppearance_; }
    void changeSetting(const QString& key, QJsonValue value);
    bool ready() const { return ready_; }
    Mode defaultMode() const;
    bool running() const { return running_; }
    void setRunning(bool running);
    void addText(QString text, Mode mode);
    void importFiles(QStringList files, Mode mode);
    void readClipboard(bool addDirectly = false, Mode mode = Mode::Video, bool history = false);
    void queueClipboard(Mode mode);
    void removeClipboardRows(QModelIndexList selection);
    void clearClipboard();
    void retry(int row);
    void retryFailed();
    void cancel(int row);
    void remove(int row);
    void clearFinished();
    QString jobUrl(int row) const;
    QString jobFile(int row) const;
    void revealJobFile(int row);
    QString jobLog(int row) const;
    QString outputFolder() const;
    void requestTools(std::optional<Tool> tool = {}, bool install = false);
    void openToolsFolder();
    void loadLibrary(bool refresh);
    void queueBooks(const QModelIndexList& selection);
    void openBooksFolder();
    void openLibation();

signals:
    void initialized();
    void queueChanged();
    void logChanged(int row);
    void notice(const QString& text);
    void toolActivity(const QString& phase, qint64 done, qint64 total);
    void libraryActivity(const QString& phase);
    void openFolder(const QString& folder);

private:
    enum class Status { Queued, Running, Cancelling, Completed, Cancelled, Failed, Paused };
    struct Job {
        quint64 id = 0;
        QString url, title, file, error, phase, log;
        Mode mode = Mode::Video;
        Status status = Status::Queued;
        std::stop_source stop;
        int streams = 0, stream = 0, item = 0, items = 0;
        double done = 0, total = 0, speed = 0, eta = 0;
    };
    struct ToolState { QString local, available, status; };
    struct ToolRequest { std::optional<Tool> tool; bool install, startup = false, missingOnly = false; };

    void enqueue(const QStringList& urls, Mode mode, const QStringList& titles = {});
    void ingest(const QStringList& urls, bool direct, Mode mode);
    void queueSave();
    void queueSnapshot();
    void pump();
    void startJob(int row);
    void completeJob(quint64 id, QString error, bool cancelled);
    void applyUpdates(quint64 id, const QList<Update>& updates);
    void refreshJob(int row);
    bool isActive(const Job& job) const;
    int indexOf(quint64 id) const;
    void beginTools(ToolRequest request);
    void beginLibrary(bool refresh, bool folderOnly);
    void refreshTool(Tool tool);
    void post(std::function<void()> action);
    std::stop_token stop() const { return lifetime_.get_token(); }

    Paths paths_;
    QJsonObject settings_;
    QJsonObject legacyAppearance_;
    QList<Job> queue_;
    std::unordered_map<quint64, int> rowById_;
    quint64 nextId_ = 1;
    QList<Book> titles_;
    std::array<ToolState, toolCount> toolState_{};
    std::deque<ToolRequest> toolRequests_;
    QThreadPool tasks_, writes_;
    std::stop_source lifetime_;
    QTimer saveTimer_;
    bool queueWritable_ = true, ready_ = false, started_ = false, closing_ = false, running_ = false;
    bool toolsBusy_ = false, audibleBusy_ = false, watchedReadPending_ = false, watchedReadAgain_ = false;
    bool triedMissingTools_ = false;
    int active_ = 0, activeBooks_ = 0;
};

}
