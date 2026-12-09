#include "main_window.hpp"

#include <universalvideodownloader/main_view_model.hpp>
#include <titania/application.hpp>
#include <titania/docking.hpp>
#include <titania/settings_window.hpp>
#include <titania/theme.hpp>

#include <DockAreaTitleBar.h>
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>
#include <DockWidgetTab.h>
#include <ElidingLabel.h>
#include <QAction>
#include <QClipboard>
#include <algorithm>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHeaderView>
#include <QLabel>
#include <QMenuBar>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QScreen>
#include <QSettings>
#include <QStatusBar>
#include <QTableView>
#include <QToolButton>
#include <QVBoxLayout>

namespace universalvideodownloader::ui {
namespace {

QSettings windowSettings()
{
    const auto overrideHome = qEnvironmentVariable("UVD_HOME").trimmed();
    if (overrideHome.isEmpty()) return QSettings{};
    return QSettings(overrideHome + "/window.ini", QSettings::IniFormat);
}

QVBoxLayout* pane()
{
    auto* layout = new QVBoxLayout(new QWidget);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);
    return layout;
}

QHBoxLayout* actionRow(QVBoxLayout* parent)
{
    auto* layout = new QHBoxLayout;
    layout->setSpacing(8);
    parent->addLayout(layout);
    return layout;
}

void button(QHBoxLayout* row, QAction* action)
{
    auto* widget = new QToolButton;
    widget->setToolButtonStyle(Qt::ToolButtonTextOnly);
    widget->setDefaultAction(action);
    row->addWidget(widget);
}

QTableView* table(QVBoxLayout* layout, QAbstractItemModel& model, int stretchColumn = 0)
{
    auto* table = new QTableView;
    table->setModel(&model);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(28);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->horizontalHeader()->setSectionResizeMode(stretchColumn, QHeaderView::Stretch);
    table->setWordWrap(false);
    layout->addWidget(table, 1);
    return table;
}

QComboBox* modes(QHBoxLayout* row)
{
    auto* combo = new QComboBox;
    combo->addItems({"Video", "Audio", "Gallery", "Twitch video", "Twitch chat", "Twitch chat video"});
    auto* label = new QLabel("&Mode");
    label->setBuddy(combo);
    row->addWidget(label);
    row->addWidget(combo);
    return combo;
}

} // namespace

MainWindow::MainWindow(MainViewModel& model, bool smoke) : model_(model), smoke_(smoke)
{
    setWindowTitle("Universal Video Downloader");
    setMinimumSize(800, 500);
    resize(1280, 800);
    if (const auto* screen = QGuiApplication::primaryScreen()) move(screen->availableGeometry().center() - rect().center());
    setAcceptDrops(true);
    commands();
    panes();
    QByteArray dockState;
    if (!smoke_) {
        auto storage = windowSettings();
        restoredGeometry_ = restoreGeometry(storage.value("window/geometry").toByteArray());
        dockState = storage.value("window/docks").toByteArray();
    }
    restoreDockLayout(dockState);
    statusBar()->showMessage("Loading queue…");
    connect(&model_, &MainViewModel::initialized, this, [this] {
        importAppearance();
        mode_->setCurrentIndex(static_cast<int>(model_.defaultMode()));
        clipboardMode_->setCurrentIndex(static_cast<int>(model_.defaultMode()));
        statusBar()->showMessage("Ready", 3000);
        refreshActions();
    });
    connect(&model_, &MainViewModel::notice, this, [this](const QString& message) {
        statusBar()->showMessage(message, 9000);
        statusBar()->setToolTip(message);
    });
    connect(&model_, &MainViewModel::queueChanged, this, [this] { refreshActions(); });
    connect(&model_, &MainViewModel::logChanged, this, [this](int row) {
        if (row == selectedJob()) refreshLog();
    });
    connect(&model_, &MainViewModel::openFolder, this, [this](const QString& folder) { openPath(folder); });
    connect(&model_, &MainViewModel::toolActivity, this, [this](const QString& phase, qint64 done, qint64 total) {
        toolsPhase_->setText(phase);
        toolsPhase_->setVisible(!phase.isEmpty());
        toolProgress_->setVisible(total > 0);
        if (total > 0) toolProgress_->setValue(static_cast<int>(std::clamp(100.0 * static_cast<double>(done) / static_cast<double>(total), 0.0, 100.0)));
        if (!phase.isEmpty()) statusBar()->showMessage(phase, 5000);
    });
    connect(&model_, &MainViewModel::libraryActivity, this, [this](const QString& phase) {
        libraryPhase_->setText(phase);
        libraryPhase_->setVisible(!phase.isEmpty());
        if (!phase.isEmpty()) statusBar()->showMessage(phase, 5000);
    });
    refreshActions();
}

void MainWindow::importAppearance()
{
    const auto legacy = model_.legacyAppearance();
    if (legacy.isEmpty()) return;
    if (!titania::storedAccent() && legacy["useCustomAccent"].toBool() && qEnvironmentVariableIsEmpty("UVD_HOME")) {
        const auto color = QColor::fromString(legacy["customAccent"].toString());
        if (color.isValid()) {
            titania::storeAccent(color);
            titania::applyTheme(*qApp);
        }
    }
    if (restoredGeometry_) return;
    const auto* screen = QGuiApplication::screenAt({legacy["windowX"].toInt(), legacy["windowY"].toInt()});
    if (!screen || !legacy.contains("windowWidth") || !legacy.contains("windowHeight")) return;
    const auto area = screen->availableGeometry();
    const int w = std::clamp(legacy["windowWidth"].toInt(), minimumWidth(), std::max(minimumWidth(), area.width()));
    const int h = std::clamp(legacy["windowHeight"].toInt(), minimumHeight(), std::max(minimumHeight(), area.height()));
    const int x = std::clamp(legacy["windowX"].toInt(), area.left(), std::max(area.left(), area.right() - w + 1));
    const int y = std::clamp(legacy["windowY"].toInt(), area.top(), std::max(area.top(), area.bottom() - h + 1));
    setGeometry(x, y, w, h);
    if (legacy["windowMaximized"].toBool()) showMaximized();
}

void MainWindow::commands()
{
    const auto action = [this](QMenu* menu, const QString& label, auto handler, const QKeySequence& shortcut = {}) {
        auto* item = menu->addAction(label);
        if (!shortcut.isEmpty()) item->setShortcut(shortcut);
        connect(item, &QAction::triggered, this, handler);
        return item;
    };
    auto* file = menuBar()->addMenu("&File");
    import_ = action(file, "Import links…", [this] {
        const auto paths = QFileDialog::getOpenFileNames(this, "Import links", {}, "Text files (*.txt *.url);;All files (*)");
        if (!paths.isEmpty()) model_.importFiles(paths, static_cast<Mode>(mode_->currentIndex()));
    });
    action(file, "Open download folder", [this] { openPath(model_.outputFolder()); });
    file->addSeparator();
    settingsAction_ = action(file, "&Settings", [this] { showSettings(); }, QKeySequence("Ctrl+,"));
    file->addSeparator();
    action(file, "E&xit", [this] { close(); }, QKeySequence::Quit);

    view_ = menuBar()->addMenu("&View");
    auto* queue = menuBar()->addMenu("&Queue");
    add_ = action(queue, "Add links", [this] {
        model_.addText(input_->toPlainText(), static_cast<Mode>(mode_->currentIndex()));
    }, QKeySequence("Ctrl+Return"));
    paste_ = action(queue, "Add from clipboard", [this] { model_.readClipboard(true, static_cast<Mode>(mode_->currentIndex())); });
    queue->addSeparator();
    start_ = action(queue, "Start queue", [this] { model_.setRunning(!model_.running()); });
    cancel_ = action(queue, "Cancel selected download", [this] { model_.cancel(selectedJob()); });
    retry_ = action(queue, "Retry selected download", [this] { model_.retry(selectedJob()); });
    retryAll_ = action(queue, "Retry failed downloads", [this] { model_.retryFailed(); });
    remove_ = action(queue, "Remove selected download", [this] { model_.remove(selectedJob()); });
    clearFinished_ = action(queue, "Clear finished downloads", [this] { model_.clearFinished(); });
    queue->addSeparator();
    copyLink_ = action(queue, "Copy download link", [this] { QApplication::clipboard()->setText(model_.jobUrl(selectedJob())); });
    openFile_ = action(queue, "Open downloaded file", [this] { openPath(model_.jobFile(selectedJob())); });
    showFile_ = action(queue, "Show downloaded file in folder", [this] { model_.revealJobFile(selectedJob()); });

    auto* clipboard = menuBar()->addMenu("&Clipboard");
    clipQueue_ = action(clipboard, "Queue checked links", [this] { model_.queueClipboard(static_cast<Mode>(clipboardMode_->currentIndex())); });
    history_ = action(clipboard, "Scan clipboard history", [this] { model_.readClipboard(false, Mode::Video, true); });
    clipRemove_ = action(clipboard, "Remove selected links", [this] { model_.removeClipboardRows(clipboard_->selectionModel()->selectedRows()); });
    clipClear_ = action(clipboard, "Clear clipboard list", [this] { model_.clearClipboard(); });

    auto* audible = menuBar()->addMenu("&Audible");
    load_ = action(audible, "Load library", [this] { model_.loadLibrary(false); });
    refresh_ = action(audible, "Refresh from Audible", [this] { model_.loadLibrary(true); });
    queueBook_ = action(audible, "Queue selected titles", [this] { model_.queueBooks(books_->selectionModel()->selectedRows()); });
    booksFolder_ = action(audible, "Open Books folder", [this] { model_.openBooksFolder(); });
    openLibation_ = action(audible, "Open Libation", [this] { model_.openLibation(); });

    auto* tools = menuBar()->addMenu("&Tools");
    checkTools_ = action(tools, "Check for tool updates", [this] { model_.requestTools(); }, QKeySequence::Refresh);
    installTool_ = action(tools, "Install or update selected tool", [this] {
        const auto row = tools_->currentIndex().row();
        if (row >= 0 && row < toolCount) model_.requestTools(static_cast<Tool>(row), true);
    });
    toolsFolder_ = action(tools, "Open tools folder", [this] { model_.openToolsFolder(); });

    auto* help = menuBar()->addMenu("&Help");
    action(help, "Documentation", [] { QDesktopServices::openUrl(QUrl("https://github.com/ianrastall/universal-video-downloader#readme")); }, QKeySequence::HelpContents);
    help->addSeparator();
    action(help, "About Universal Video Downloader", [this] { titania::showAbout(this); });
}

void MainWindow::panes()
{
    ads::CDockManager::setConfigFlag(ads::CDockManager::DockAreaHasCloseButton, false);
    docks_ = new ads::CDockManager(this);
    setCentralWidget(docks_);
    connect(docks_, &ads::CDockManager::dockAreaCreated, this, [](ads::CDockAreaWidget* area) {
        area->titleBar()->setContextMenuPolicy(Qt::PreventContextMenu);
    });
    auto dock = [this](const QString& key, const QString& caption, QVBoxLayout* layout) {
        auto* panel = new ads::CDockWidget(docks_, caption);
        panel->setObjectName(key);
        panel->setWidget(layout->parentWidget());
        panel->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        panel->tabWidget()->setContextMenuPolicy(Qt::PreventContextMenu);
        panel->setToggleViewActionMode(ads::CDockWidget::ActionModeShow);
        view_->addAction(panel->toggleViewAction());
        return panel;
    };

    auto* queuePane = pane();
    auto* inputLabel = new QLabel("&Links");
    input_ = new QPlainTextEdit;
    input_->setPlaceholderText("Paste links, one per line, or drop links and text files here.");
    input_->setMaximumHeight(100);
    input_->setTabChangesFocus(true);
    input_->setAcceptDrops(false);
    inputLabel->setBuddy(input_);
    queuePane->addWidget(inputLabel);
    queuePane->addWidget(input_);
    auto* inputCommands = actionRow(queuePane);
    mode_ = modes(inputCommands);
    button(inputCommands, add_);
    button(inputCommands, paste_);
    button(inputCommands, import_);
    inputCommands->addStretch();
    button(inputCommands, start_);
    queuePhase_ = new QLabel;
    queuePane->addWidget(queuePhase_);
    queue_ = table(queuePane, model_.jobs);
    queue_->setSelectionMode(QAbstractItemView::SingleSelection);
    queue_->setColumnWidth(1, 124);
    queue_->setColumnWidth(2, 100);
    queue_->setColumnWidth(3, 180);
    auto* queueCommands = actionRow(queuePane);
    button(queueCommands, cancel_);
    button(queueCommands, retry_);
    button(queueCommands, openFile_);
    queueCommands->addStretch();
    queueDock_ = dock("queue", "Jobs", queuePane);
    auto* central = docks_->addDockWidget(ads::CenterDockWidgetArea, queueDock_);

    auto* clipboardPane = pane();
    auto* clipboardCommands = actionRow(clipboardPane);
    clipboardMode_ = modes(clipboardCommands);
    button(clipboardCommands, clipQueue_);
    button(clipboardCommands, history_);
    clipboardCommands->addStretch();
    button(clipboardCommands, clipRemove_);
    clipboard_ = table(clipboardPane, model_.clipboard);
    docks_->addDockWidgetTabToArea(dock("clipboard", "Clipboard", clipboardPane), central);

    auto* toolsPane = pane();
    auto* toolCommands = actionRow(toolsPane);
    button(toolCommands, checkTools_);
    button(toolCommands, installTool_);
    button(toolCommands, toolsFolder_);
    toolCommands->addStretch();
    toolsPhase_ = new QLabel;
    toolsPhase_->setWordWrap(true);
    toolsPhase_->hide();
    toolsPane->addWidget(toolsPhase_);
    toolProgress_ = new QProgressBar;
    toolProgress_->hide();
    toolsPane->addWidget(toolProgress_);
    tools_ = table(toolsPane, model_.tools, 3);
    tools_->setSelectionMode(QAbstractItemView::SingleSelection);
    tools_->setColumnWidth(0, 160);
    tools_->setColumnWidth(1, 160);
    tools_->setColumnWidth(2, 160);
    docks_->addDockWidgetTabToArea(dock("tools", "Tools", toolsPane), central);

    auto* libraryPane = pane();
    auto* libraryCommands = actionRow(libraryPane);
    button(libraryCommands, load_);
    button(libraryCommands, refresh_);
    button(libraryCommands, queueBook_);
    button(libraryCommands, booksFolder_);
    button(libraryCommands, openLibation_);
    libraryCommands->addStretch();
    libraryPhase_ = new QLabel;
    libraryPhase_->setWordWrap(true);
    libraryPhase_->hide();
    libraryPane->addWidget(libraryPhase_);
    books_ = table(libraryPane, model_.audible);
    books_->setColumnWidth(1, 250);
    books_->setColumnWidth(2, 160);
    docks_->addDockWidgetTabToArea(dock("audible", "Audible Library", libraryPane), central);

    auto* logPane = pane();
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    auto mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setFamilies({"Cascadia Mono", "Consolas"});
    log_->setFont(mono);
    log_->setPlaceholderText("Select a job to see its log.");
    logPane->addWidget(log_);
    logDock_ = dock("log", "Download Log", logPane);
    auto* logArea = docks_->addDockWidget(ads::BottomDockWidgetArea, logDock_, central);
    docks_->setSplitterSizes(logArea, {560, 180});
    central->setCurrentDockWidget(queueDock_);

    view_->addSeparator();
    auto* fullscreen = view_->addAction("Full screen");
    fullscreen->setShortcut(QKeySequence("F11"));
    connect(fullscreen, &QAction::triggered, this, [this] { isFullScreen() ? showNormal() : showFullScreen(); });

    for (auto* item : {queue_, clipboard_, tools_, books_}) {
        connect(item->selectionModel(), &QItemSelectionModel::currentChanged, this, [this] { refreshActions(); refreshLog(); });
    }
    connect(input_, &QPlainTextEdit::textChanged, this, [this] { refreshActions(); });
    connect(&model_.clipboard, &QAbstractItemModel::rowsInserted, this, [this] { refreshActions(); });
    connect(&model_.clipboard, &QAbstractItemModel::rowsRemoved, this, [this] { refreshActions(); });
    connect(&model_.clipboard, &QAbstractItemModel::modelReset, this, [this] { refreshActions(); });
}

void MainWindow::restoreDockLayout(const QByteArray& state)
{
    if (!state.isEmpty()) {
        docks_->restoreState(state);
        for (auto* dock : docks_->dockWidgetsMap()) {
            if (!dock->isClosed()) continue;
            auto* area = dock->dockAreaWidget();
            auto* selected = area ? area->currentDockWidget() : nullptr;
            dock->toggleView(true);
            if (selected && !selected->isClosed() && area == dock->dockAreaWidget()) {
                area->setCurrentDockWidget(selected);
            }
        }
    }
    // Style the tabs after ADS has attached them and restored their saved layout.
    titania::styleDockManager(*docks_);
}

int MainWindow::selectedJob() const { return queue_->currentIndex().row(); }

void MainWindow::refreshActions()
{
    const bool ready = model_.ready();
    const auto state = model_.jobs.cell(selectedJob(), 2);
    const bool file = !model_.jobFile(selectedJob()).isEmpty();
    start_->setText(model_.running() ? "Pause queue" : "Start queue");
    queuePhase_->setText(!ready ? "Loading queue…" : model_.running() ? "Queue started" : "Queue paused");
    for (auto* action : {settingsAction_, start_, paste_, import_, retryAll_, clearFinished_, history_, checkTools_,
            toolsFolder_, load_, refresh_, booksFolder_, openLibation_}) action->setEnabled(ready);
    add_->setEnabled(ready && !input_->document()->isEmpty());
    retry_->setEnabled(state == "Failed" || state == "Cancelled");
    cancel_->setEnabled(state == "Running" || state == "Queued" || state == "Paused");
    remove_->setEnabled(!state.isEmpty() && state != "Running" && state != "Cancelling");
    copyLink_->setEnabled(selectedJob() >= 0);
    openFile_->setEnabled(file);
    showFile_->setEnabled(file);
    clipQueue_->setEnabled(ready && model_.clipboard.rowCount() > 0);
    clipClear_->setEnabled(model_.clipboard.rowCount() > 0);
    clipRemove_->setEnabled(clipboard_->currentIndex().isValid());
    queueBook_->setEnabled(books_->currentIndex().isValid());
    const int tool = tools_->currentIndex().row();
    installTool_->setEnabled(ready && tool >= 0 && tool < toolCount);
}

void MainWindow::refreshLog()
{
    const auto text = model_.jobLog(selectedJob());
    if (log_->toPlainText() == text) return;
    if (log_->hasFocus() && log_->textCursor().hasSelection()) return;
    log_->setPlainText(text);
    log_->moveCursor(QTextCursor::End);
}

void MainWindow::openPath(const QString& path)
{
    if (path.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        statusBar()->showMessage("Could not open that location.", 5000);
    }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!smoke_) {
        auto settings = windowSettings();
        settings.setValue("window/geometry", saveGeometry());
        settings.setValue("window/docks", docks_->saveState());
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (model_.ready() && (event->mimeData()->hasUrls() || event->mimeData()->hasText())) event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    if (!model_.ready()) return;
    QStringList files;
    for (const auto& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) files.append(url.toLocalFile());
    }
    const auto selected = static_cast<Mode>(mode_->currentIndex());
    if (!files.isEmpty()) model_.importFiles(files, selected);
    else if (event->mimeData()->hasText()) model_.addText(event->mimeData()->text(), selected);
    event->acceptProposedAction();
}

bool MainWindow::smokeTest()
{
    for (const auto* key : {"queue", "clipboard", "tools", "audible", "log"}) {
        auto* dock = docks_->findDockWidget(key);
        if (!dock) return false;
        auto* tab = dock->tabWidget();
        auto* area = dock->dockAreaWidget();
        auto* closeTab = tab->findChild<QAbstractButton*>("tabCloseButton");
        if (dock->features().testFlag(ads::CDockWidget::DockWidgetClosable)
            || dock->toggleViewAction()->isCheckable() || tab->contextMenuPolicy() != Qt::PreventContextMenu
            || area->titleBar()->contextMenuPolicy() != Qt::PreventContextMenu
            || (closeTab && closeTab->isVisible()) || area->titleBarButton(ads::TitleBarButtonClose)->isVisible()) {
            qWarning("Dock pane can be closed: %s", key);
            return false;
        }
        dock->toggleViewAction()->trigger();
        dock->toggleViewAction()->trigger();
        if (dock->isClosed() || !tab->isActiveTab()) return false;
    }
    auto* toolsDock = docks_->findDockWidget("tools");
    toolsDock->toggleView(false);
    if (!toolsDock->isClosed()) return false;
    restoreDockLayout(docks_->saveState());
    if (toolsDock->isClosed()) return false;
    queueDock_->dockAreaWidget()->setCurrentDockWidget(queueDock_);
    const auto tabLabelsReadable = [this](const char* selected) {
        // Render the current layout so Qt has polished the tab labels before reading their palettes.
        if (docks_->grab().isNull()) return false;
        for (const auto* key : {"queue", "clipboard", "tools", "audible"}) {
            const auto* dock = docks_->findDockWidget(key);
            if (!dock) return false;
            const auto* tab = dock->tabWidget();
            const auto* title = tab->findChild<ads::CElidingLabel*>();
            const auto background = tab->isActiveTab() ? QPalette::Base : QPalette::Button;
            if (!tab->isVisible() || !title || !title->isVisible() || title->text() != tab->text()
                || titania::contrastRatio(title->palette().color(QPalette::WindowText), qApp->palette().color(background)) < 4.5) {
                qWarning("Unreadable dock tab label %s with %s selected", key, selected);
                return false;
            }
        }
        return true;
    };
    if (!tabLabelsReadable("queue")) return false;
    for (const auto* key : {"clipboard", "tools", "audible", "queue"}) {
        auto* dock = docks_->findDockWidget(key);
        dock->dockAreaWidget()->setCurrentDockWidget(dock);
        if (!dock->tabWidget()->isActiveTab() || !tabLabelsReadable(key)) return false;
    }
    showSettings();
    return queueDock_ && logDock_ && settings_ && queue_->model() == &model_.jobs
        && clipboard_->model() == &model_.clipboard && tools_->model() == &model_.tools
        && books_->model() == &model_.audible;
}

}
