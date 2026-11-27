#pragma once

#include <QObject>
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QTimer>
#include <QUrl>
#include <memory>

#ifdef Q_OS_WIN
struct WindowsProcessAttributes;
#endif

struct RuntimeConfig {
    QString root;
    QString python;
    QString cpp;
    QString data;
};

class RuntimeSupervisor final : public QObject {
    Q_OBJECT
public:
    explicit RuntimeSupervisor(RuntimeConfig config, QObject* parent = nullptr);
    ~RuntimeSupervisor() override;
    void start();
    void stop();
    QUrl baseUrl() const { return base_; }
    QString dataDirectory() const { return config_.data; }
signals:
    void progress(const QString& text);
    void ready(const QUrl& url);
    void failed(const QString& text);
private:
    enum class Stage { Stopped, Cpp, Python, Ready, Failed };
    void launch(QProcess& process, const QString& executable, const QStringList& args,
                const QProcessEnvironment& environment, const QString& workingDirectory);
    void poll();
    void fail(const QString& message);
    RuntimeConfig config_;
    QProcess cpp_, python_;
    QFile cppLog_, pythonLog_;
    QNetworkAccessManager network_;
    QTimer timer_;
    QElapsedTimer elapsed_;
    QUrl base_, cppUrl_;
    Stage stage_ = Stage::Stopped;
    bool polling_ = false;
    bool stopping_ = false;
#ifdef Q_OS_WIN
    void* job_ = nullptr;
    std::unique_ptr<WindowsProcessAttributes> windowsAttributes_;
#endif
};
