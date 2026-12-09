#pragma once

#include <QMainWindow>

class QAction;
class QCloseEvent;
class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QTableView;
namespace ads { class CDockManager; class CDockWidget; }
namespace titania { class SettingsWindow; }
namespace universalvideodownloader { class MainViewModel; }

namespace universalvideodownloader::ui {

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(MainViewModel& model, bool smoke = false);
    bool smokeTest();
protected:
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void commands();
    void panes();
    void restoreDockLayout(const QByteArray& state);
    void showSettings();
    void refreshLog();
    void refreshActions();
    void importAppearance();
    void openPath(const QString& path);
    int selectedJob() const;

    MainViewModel& model_;
    bool smoke_;
    bool restoredGeometry_ = false;
    ads::CDockManager* docks_ = nullptr;
    ads::CDockWidget* queueDock_ = nullptr;
    ads::CDockWidget* logDock_ = nullptr;
    titania::SettingsWindow* settings_ = nullptr;
    QMenu* view_ = nullptr;
    QTableView* queue_ = nullptr;
    QTableView* clipboard_ = nullptr;
    QTableView* tools_ = nullptr;
    QTableView* books_ = nullptr;
    QComboBox* mode_ = nullptr;
    QComboBox* clipboardMode_ = nullptr;
    QPlainTextEdit* input_ = nullptr;
    QPlainTextEdit* log_ = nullptr;
    QLabel* toolsPhase_ = nullptr;
    QLabel* libraryPhase_ = nullptr;
    QLabel* queuePhase_ = nullptr;
    QProgressBar* toolProgress_ = nullptr;
    QAction *settingsAction_ = nullptr, *start_ = nullptr, *add_ = nullptr, *paste_ = nullptr,
        *import_ = nullptr, *retry_ = nullptr, *retryAll_ = nullptr, *cancel_ = nullptr, *remove_ = nullptr,
        *clearFinished_ = nullptr, *openFile_ = nullptr, *showFile_ = nullptr, *copyLink_ = nullptr,
        *clipQueue_ = nullptr, *history_ = nullptr, *clipRemove_ = nullptr, *clipClear_ = nullptr,
        *checkTools_ = nullptr, *installTool_ = nullptr, *toolsFolder_ = nullptr, *load_ = nullptr,
        *refresh_ = nullptr, *queueBook_ = nullptr, *booksFolder_ = nullptr, *openLibation_ = nullptr;
};
}
