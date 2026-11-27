#include "MainWindow.h"
#include "RuntimeSupervisor.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QVBoxLayout>
#include <QWebEngineDownloadRequest>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineView>

namespace {
bool sameOrigin(const QUrl& a, const QUrl& b) {
    return a.scheme() == b.scheme() && a.host() == b.host() && a.port() == b.port();
}

class LocalPage final : public QWebEnginePage {
public:
    LocalPage(QWebEngineProfile* profile, QUrl base, QObject* parent)
        : QWebEnginePage(profile, parent), base_(std::move(base)) {}
protected:
    bool acceptNavigationRequest(const QUrl& url, NavigationType type, bool) override {
        if(sameOrigin(url, base_) || url == QUrl("about:blank") || url.scheme() == "blob") return true;
        if(type == NavigationTypeLinkClicked && (url.scheme() == "https" || url.scheme() == "http"))
            QDesktopServices::openUrl(url);
        return false;
    }
private:
    QUrl base_;
};

class DesktopView final : public QWebEngineView {
public:
    DesktopView(QWebEngineProfile* profile, QUrl base, QWidget* parent)
        : QWebEngineView(parent), profile_(profile), base_(std::move(base)) {
        setPage(new LocalPage(profile, base_, this));
        settings()->setAttribute(QWebEngineSettings::JavascriptCanOpenWindows, true);
        settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, false);
    }
protected:
    QWebEngineView* createWindow(QWebEnginePage::WebWindowType) override {
        auto* popup = new QDialog(window());
        popup->setAttribute(Qt::WA_DeleteOnClose);
        popup->setWindowTitle(QStringLiteral("EBSD Studio"));
        popup->resize(1100, 800);
        auto* layout = new QVBoxLayout(popup);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* view = new DesktopView(profile_, base_, popup);
        layout->addWidget(view);
        connect(view, &QWebEngineView::titleChanged, popup, &QDialog::setWindowTitle);
        connect(view->page(), &QWebEnginePage::windowCloseRequested, popup, &QDialog::close);
        popup->show();
        return view;
    }
private:
    QWebEngineProfile* profile_;
    QUrl base_;
};

// Element Plus palette, so the native frame and the web page read as one
// surface instead of a dark toolbar bolted onto a white page.
constexpr auto kStyle = R"(
QMainWindow, QDialog { background: #ffffff; }
QMenuBar { background: #ffffff; border-bottom: 1px solid #e4e7ed; padding: 2px 4px; }
QMenuBar::item { padding: 5px 10px; border-radius: 4px; color: #303133; }
QMenuBar::item:selected { background: #f0f2f5; }
QStatusBar { background: #fafafa; border-top: 1px solid #e4e7ed; color: #606266; }
QStatusBar::item { border: 0; }
QStatusBar QLabel { color: #606266; }
#startPage { background: #f5f7fa; }
#startCard { background: #ffffff; border: 1px solid #e4e7ed; border-radius: 10px; }
#startBrand { font-size: 22px; font-weight: 600; color: #303133; }
#startTitle { font-size: 14px; color: #303133; }
#startMessage { font-size: 13px; color: #909399; }
#startCard[failed="true"] #startTitle { color: #f56c6c; font-weight: 600; }
#startCard[failed="true"] #startMessage { color: #606266; }
QProgressBar { background: #ebeef5; border: 0; border-radius: 2px; max-height: 4px; }
QProgressBar::chunk { background: #409eff; border-radius: 2px; }
QPushButton { color: #606266; background: #ffffff; border: 1px solid #dcdfe6;
              border-radius: 4px; padding: 7px 16px; font-size: 13px; }
QPushButton:hover { color: #409eff; border-color: #c6e2ff; background: #ecf5ff; }
QPushButton#primary { color: #ffffff; background: #409eff; border-color: #409eff; }
QPushButton#primary:hover { background: #79bbff; border-color: #79bbff; }
)";

void repolish(QWidget* root) {
    root->style()->unpolish(root);
    root->style()->polish(root);
    for(auto* child : root->findChildren<QWidget*>()) {
        child->style()->unpolish(child);
        child->style()->polish(child);
    }
}
}

MainWindow::MainWindow(RuntimeSupervisor& runtime, QWebEngineProfile& profile)
    : runtime_(runtime) {
    setWindowTitle(QStringLiteral("EBSD Studio"));
    resize(1440, 960);
    setMinimumSize(1000, 680);
    setStyleSheet(QString::fromUtf8(kStyle));

    buildMenus();
    stack_ = new QStackedWidget;
    stack_->addWidget(buildStartPage());
    setCentralWidget(stack_);

    engineDot_ = new QLabel;
    engineText_ = new QLabel;
    statusBar()->setSizeGripEnabled(false);
    statusBar()->addPermanentWidget(engineDot_);
    statusBar()->addPermanentWidget(engineText_);
    setEngineState(EngineState::Starting);

    connect(&runtime_, &RuntimeSupervisor::progress, startMessage_, &QLabel::setText);
    connect(&runtime_, &RuntimeSupervisor::failed, this, &MainWindow::showFailure);
    connect(&runtime_, &RuntimeSupervisor::ready, this, [this, &profile](const QUrl& url) {
        startMessage_->setText(QStringLiteral("正在載入介面…"));
        view_ = new DesktopView(&profile, url, stack_);
        stack_->addWidget(view_);
        connect(view_, &QWebEngineView::titleChanged, this, [this](const QString& title) {
            const bool meaningful = !title.isEmpty() && !title.startsWith("http") && title != "EBSD Studio";
            setWindowTitle(meaningful ? title + QStringLiteral(" — EBSD Studio") : QStringLiteral("EBSD Studio"));
        });
        connect(view_, &QWebEngineView::loadFinished, this, [this](bool ok) {
            if(!initialLoadDone_) {
                // Keep the start card up until the first page has rendered,
                // so the user never sees a blank white view.
                if(!ok) { showFailure(QStringLiteral("介面載入失敗。請開啟記錄資料夾查看 python.log。")); return; }
                initialLoadDone_ = true;
                stack_->setCurrentWidget(view_);
                setEngineState(EngineState::Ready);
                for(auto* action : webActions_) action->setEnabled(true);
                view_->setFocus();
            } else if(!ok) {
                // Later failures are usually aborted navigations or downloads;
                // they must not replace the whole UI with the failure card.
                statusBar()->showMessage(QStringLiteral("頁面未完整載入，可按 F5 重新整理。"), 8000);
            }
        });
        connect(view_->page(), &QWebEnginePage::renderProcessTerminated, this,
                [this](QWebEnginePage::RenderProcessTerminationStatus status, int code) {
                    if(status == QWebEnginePage::NormalTerminationStatus) return;
                    showFailure(QStringLiteral("網頁繪製程序意外結束（代碼 %1）。請重新開啟 EBSD Studio。").arg(code));
                });
        view_->load(url);
    });
    connect(&profile, &QWebEngineProfile::downloadRequested, this, [this](QWebEngineDownloadRequest* download) {
        const auto suggested = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) + "/" +
                               QFileInfo(download->suggestedFileName()).fileName();
        const auto path = QFileDialog::getSaveFileName(this, QStringLiteral("儲存檔案"), suggested);
        if(path.isEmpty()) { download->cancel(); return; }
        download->setDownloadDirectory(QFileInfo(path).absolutePath());
        download->setDownloadFileName(QFileInfo(path).fileName());
        statusBar()->showMessage(QStringLiteral("正在下載 %1…").arg(QFileInfo(path).fileName()));
        connect(download, &QWebEngineDownloadRequest::stateChanged, this, [this, download](auto state) {
            if(state == QWebEngineDownloadRequest::DownloadCompleted)
                statusBar()->showMessage(QStringLiteral("已儲存 %1").arg(download->downloadFileName()), 12000);
            else if(state == QWebEngineDownloadRequest::DownloadInterrupted)
                statusBar()->showMessage(QStringLiteral("下載失敗：%1").arg(download->interruptReasonString()), 12000);
        });
        download->accept();
    });
}

void MainWindow::buildMenus() {
    auto* file = menuBar()->addMenu(QStringLiteral("檔案(&F)"));
    file->addAction(QStringLiteral("開啟資料資料夾"), this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(runtime_.dataDirectory()));
    });
    file->addAction(QStringLiteral("開啟記錄資料夾"), this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(runtime_.dataDirectory() + "/logs"));
    });
    file->addSeparator();
    file->addAction(QStringLiteral("結束(&X)"), QKeySequence::Quit, this, &QWidget::close);

    auto* viewMenu = menuBar()->addMenu(QStringLiteral("檢視(&V)"));
    const auto add = [&](const QString& text, const QList<QKeySequence>& keys, auto slot) {
        auto* action = viewMenu->addAction(text, this, slot);
        action->setShortcuts(keys);
        action->setShortcutContext(Qt::WindowShortcut);
        action->setEnabled(false);  // enabled once the web view exists
        webActions_.append(action);
    };
    add(QStringLiteral("上一頁"), {QKeySequence::Back}, [this] { view_->back(); });
    add(QStringLiteral("下一頁"), {QKeySequence::Forward}, [this] { view_->forward(); });
    add(QStringLiteral("重新整理"), {QKeySequence(Qt::Key_F5), QKeySequence(Qt::CTRL | Qt::Key_R)},
        [this] { view_->reload(); });
    viewMenu->addSeparator();
    add(QStringLiteral("放大"), {QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::CTRL | Qt::Key_Plus)},
        [this] { view_->setZoomFactor(qMin(view_->zoomFactor() + 0.1, 3.0)); });
    add(QStringLiteral("縮小"), {QKeySequence(Qt::CTRL | Qt::Key_Minus)},
        [this] { view_->setZoomFactor(qMax(view_->zoomFactor() - 0.1, 0.5)); });
    add(QStringLiteral("實際大小"), {QKeySequence(Qt::CTRL | Qt::Key_0)}, [this] { view_->setZoomFactor(1.0); });

    auto* help = menuBar()->addMenu(QStringLiteral("說明(&H)"));
    help->addAction(QStringLiteral("關於 EBSD Studio"), this, [this] {
        QMessageBox::about(this, QStringLiteral("關於 EBSD Studio"),
            QStringLiteral("<b>EBSD Studio</b> %1<br><br>EBSD 量測檔管理、晶向分析與自動化報表。"
                           "<br><br>資料位置：<br>%2")
                .arg(QCoreApplication::applicationVersion(), runtime_.dataDirectory().toHtmlEscaped()));
    });
}

QWidget* MainWindow::buildStartPage() {
    auto* page = new QWidget;
    page->setObjectName("startPage");
    page->setAttribute(Qt::WA_StyledBackground);
    auto* outer = new QVBoxLayout(page);
    outer->addStretch(3);

    auto* card = new QWidget;
    card->setObjectName("startCard");
    card->setAttribute(Qt::WA_StyledBackground);
    card->setFixedWidth(440);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(36, 32, 36, 32);
    layout->setSpacing(0);

    auto* brand = new QLabel(QStringLiteral("EBSD Studio"));
    brand->setObjectName("startBrand");
    layout->addWidget(brand);
    layout->addSpacing(20);

    startTitle_ = new QLabel(QStringLiteral("正在啟動本機分析服務"));
    startTitle_->setObjectName("startTitle");
    layout->addWidget(startTitle_);
    layout->addSpacing(6);

    startMessage_ = new QLabel(QStringLiteral("準備中…"));
    startMessage_->setObjectName("startMessage");
    startMessage_->setWordWrap(true);
    startMessage_->setTextFormat(Qt::PlainText);
    layout->addWidget(startMessage_);
    layout->addSpacing(20);

    startProgress_ = new QProgressBar;
    startProgress_->setRange(0, 0);
    startProgress_->setTextVisible(false);
    layout->addWidget(startProgress_);

    failureActions_ = new QWidget;
    auto* buttons = new QHBoxLayout(failureActions_);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(10);
    buttons->addStretch();
    auto* quit = new QPushButton(QStringLiteral("結束"));
    connect(quit, &QPushButton::clicked, this, &QWidget::close);
    auto* logs = new QPushButton(QStringLiteral("開啟記錄資料夾"));
    logs->setObjectName("primary");
    connect(logs, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(runtime_.dataDirectory() + "/logs"));
    });
    buttons->addWidget(quit);
    buttons->addWidget(logs);
    failureActions_->hide();
    layout->addWidget(failureActions_);

    outer->addWidget(card, 0, Qt::AlignHCenter);
    outer->addStretch(4);
    return page;
}

void MainWindow::setEngineState(EngineState state) {
    static constexpr const char* colors[] = {"#e6a23c", "#67c23a", "#f56c6c"};
    static const QString labels[] = {QStringLiteral("引擎啟動中"), QStringLiteral("引擎就緒"),
                                     QStringLiteral("引擎已停止")};
    const auto index = static_cast<int>(state);
    engineDot_->setStyleSheet(QStringLiteral("color:%1;font-size:9px;").arg(colors[index]));
    engineDot_->setText(QStringLiteral("●"));
    engineText_->setText(labels[index] + QStringLiteral("  "));
}

void MainWindow::showFailure(const QString& message) {
    stack_->setCurrentIndex(0);
    auto* card = stack_->widget(0)->findChild<QWidget*>("startCard");
    card->setProperty("failed", true);
    repolish(card);
    startTitle_->setText(QStringLiteral("無法啟動 EBSD Studio"));
    startMessage_->setText(message);
    startMessage_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    startProgress_->hide();
    failureActions_->show();
    setEngineState(EngineState::Failed);
    for(auto* action : webActions_) action->setEnabled(false);
}
