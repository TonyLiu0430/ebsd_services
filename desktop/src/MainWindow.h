#pragma once

#include <QMainWindow>
#include <QUrl>

class QAction;
class QLabel;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class QWebEngineProfile;
class QWebEngineView;
class RuntimeSupervisor;

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(RuntimeSupervisor& runtime, QWebEngineProfile& profile);
private:
    enum class EngineState { Starting, Ready, Failed };
    void buildMenus();
    QWidget* buildStartPage();
    void setEngineState(EngineState state);
    void showFailure(const QString& message);

    RuntimeSupervisor& runtime_;
    QStackedWidget* stack_ = nullptr;
    QLabel* startTitle_ = nullptr;
    QLabel* startMessage_ = nullptr;
    QProgressBar* startProgress_ = nullptr;
    QWidget* failureActions_ = nullptr;
    QLabel* engineDot_ = nullptr;
    QLabel* engineText_ = nullptr;
    QList<QAction*> webActions_;
    QWebEngineView* view_ = nullptr;
    bool initialLoadDone_ = false;
};
