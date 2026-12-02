#include "RuntimeSupervisor.h"

#include <QDir>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QTcpServer>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#include <vector>

struct WindowsProcessAttributes {
    STARTUPINFOEXW startup{};
    std::vector<BYTE> storage;
    HANDLE job = nullptr;
    bool initialized = false;

    bool initialize(HANDLE handle) {
        job = handle;
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        storage.resize(size);
        startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if(!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size)) return false;
        initialized = true;
        return UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                         &job, sizeof(job), nullptr, nullptr);
    }
    ~WindowsProcessAttributes() {
        if(initialized) DeleteProcThreadAttributeList(startup.lpAttributeList);
    }
};
#endif

namespace {
quint16 availablePort() {
    QTcpServer server;
    if(!server.listen(QHostAddress::LocalHost, 0)) return 0;
    return server.serverPort();
}
}

RuntimeSupervisor::RuntimeSupervisor(RuntimeConfig config, QObject* parent)
    : QObject(parent), config_(std::move(config)) {
    timer_.setInterval(350);
    connect(&timer_, &QTimer::timeout, this, &RuntimeSupervisor::poll);
    for(auto* process : {&cpp_, &python_}) {
#ifdef Q_OS_WIN
        process->setCreateProcessArgumentsModifier([this](QProcess::CreateProcessArguments* args) {
            // Assign at creation time so Python launchers cannot spawn an
            // untracked interpreter before a later QProcess::started handler.
            auto& startup = windowsAttributes_->startup;
            startup.StartupInfo = *args->startupInfo;
            startup.StartupInfo.cb = sizeof(STARTUPINFOEXW);
            args->startupInfo = &startup.StartupInfo;
            args->flags |= CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT;
        });
#endif
        connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
            if(!stopping_ && error == QProcess::FailedToStart)
                fail(QStringLiteral("無法啟動 %1：%2").arg(process->program(), process->errorString()));
        });
        connect(process, &QProcess::finished, this, [this, process](int code, QProcess::ExitStatus) {
            if(!stopping_) fail(QStringLiteral("%1 意外結束（代碼 %2）。記錄檔位於 %3/logs。")
                               .arg(QFileInfo(process->program()).fileName()).arg(code).arg(config_.data));
        });
    }
}

RuntimeSupervisor::~RuntimeSupervisor() { stop(); }

void RuntimeSupervisor::launch(QProcess& process, const QString& executable, const QStringList& args,
                               const QProcessEnvironment& environment, const QString& workingDirectory) {
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(workingDirectory);
    process.setProgram(executable);
    process.setArguments(args);
    process.setProcessChannelMode(QProcess::MergedChannels);
    auto* log = &process == &cpp_ ? &cppLog_ : &pythonLog_;
    connect(&process, &QProcess::readyReadStandardOutput, this, [log, &process] {
        log->write(process.readAllStandardOutput());
        log->flush();
    });
    process.start();
}

void RuntimeSupervisor::start() {
    if(stage_ != Stage::Stopped) return;
    if(!QFileInfo::exists(config_.python) || !QFileInfo::exists(config_.cpp) ||
       !QFileInfo::exists(config_.root + "/frontend/.output/public/index.html")) {
        fail(QStringLiteral("找不到執行環境檔案。請先建置 Python、C++ 與桌面前端，或重新安裝。"));
        return;
    }
    if(!QDir().mkpath(config_.data + "/logs") || !QDir().mkpath(config_.data + "/work")) {
        fail(QStringLiteral("無法建立資料資料夾：%1").arg(config_.data));
        return;
    }
    cppLog_.setFileName(config_.data + "/logs/cpp.log");
    pythonLog_.setFileName(config_.data + "/logs/python.log");
    if(!cppLog_.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
       !pythonLog_.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fail(QStringLiteral("無法開啟後端記錄檔。"));
        return;
    }
#ifdef Q_OS_WIN
    job_ = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!job_ || !SetInformationJobObject(static_cast<HANDLE>(job_), JobObjectExtendedLimitInformation,
                                        &limits, sizeof(limits))) {
        fail(QStringLiteral("無法建立 Windows 程序群組。"));
        return;
    }
    windowsAttributes_ = std::make_unique<WindowsProcessAttributes>();
    if(!windowsAttributes_->initialize(static_cast<HANDLE>(job_))) {
        fail(QStringLiteral("無法設定後端程序生命週期。"));
        return;
    }
#endif
    const auto cppPort = availablePort();
    auto pyPort = availablePort();
    for(int attempt = 0; pyPort == cppPort && attempt < 10; ++attempt) pyPort = availablePort();
    if(!cppPort || !pyPort || cppPort == pyPort) {
        fail(QStringLiteral("沒有可用的本機連接埠。"));
        return;
    }
    cppUrl_ = QUrl(QStringLiteral("http://127.0.0.1:%1").arg(cppPort));
    base_ = QUrl(QStringLiteral("http://127.0.0.1:%1").arg(pyPort));
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("EBSD_HTTP_HOST", "127.0.0.1");
    environment.insert("EBSD_HTTP_PORT", QString::number(cppPort));
    stage_ = Stage::Cpp;
    elapsed_.start();
    emit progress(QStringLiteral("啟動 EBSD 計算引擎（1/2）…"));
    launch(cpp_, config_.cpp, {}, environment, config_.data + "/work");
    timer_.start();
}

void RuntimeSupervisor::poll() {
    if(stage_ != Stage::Cpp && stage_ != Stage::Python) return;
    if(elapsed_.elapsed() > 120000) {
        fail(QStringLiteral("後端啟動逾時。記錄檔位於 %1/logs。").arg(config_.data));
        return;
    }
    if(polling_) return;
    polling_ = true;
    const bool testingCpp = stage_ == Stage::Cpp;
    QNetworkRequest request((testingCpp ? cppUrl_ : base_).resolved(QUrl(testingCpp ? "/health" : "/api/health")));
    request.setTransferTimeout(1500);
    auto* reply = network_.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, testingCpp] {
        polling_ = false;
        const auto expected = testingCpp ? "ebsd-cpp" : "ebsd-python";
        const auto body = QJsonDocument::fromJson(reply->readAll()).object();
        const bool ok = reply->error() == QNetworkReply::NoError &&
                        body["status"].toString() == "ok" && body["service"].toString() == expected;
        reply->deleteLater();
        if(!ok || stopping_ || stage_ == Stage::Failed) return;
        if(testingCpp && stage_ == Stage::Cpp) {
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert("CPP_BACKEND_URL", cppUrl_.toString());
            env.insert("EBSD_DATA_DIR", config_.data);
            env.insert("EBSD_FRONTEND_DIR", config_.root + "/frontend/.output/public");
            env.insert("PYTHONUTF8", "1");
            env.insert("PYTHONUNBUFFERED", "1");
            env.insert("MPLBACKEND", "Agg");
            if(QFileInfo::exists(config_.root + "/runtime/python/python.exe")) {
                env.remove("PYTHONHOME");
                env.remove("PYTHONPATH");
                env.insert("CAIROCFFI_DLL_DIRECTORIES", config_.root + "/runtime/cairo");
                env.insert("EBSD_NODE_EXECUTABLE", config_.root + "/runtime/node/node.exe");
            }
            // Packaged Node is used only for report chart rendering.
            if(QFileInfo::exists(config_.root + "/runtime/node/node.exe"))
                env.insert("PATH", config_.root + "/runtime/node;" + env.value("PATH"));
            stage_ = Stage::Python;
            elapsed_.restart();
            emit progress(QStringLiteral("載入分析模組與本機資料庫（2/2）…"));
            launch(python_, config_.python, {"-X", "utf8", "-B", "-m", "app.desktop", "--port", QString::number(base_.port())},
                   env, config_.root + "/py_backend");
        } else if(!testingCpp && stage_ == Stage::Python) {
            timer_.stop();
            stage_ = Stage::Ready;
            emit ready(base_);
        }
    });
}

void RuntimeSupervisor::fail(const QString& message) {
    if(stopping_ || stage_ == Stage::Failed) return;
    timer_.stop();
    stage_ = Stage::Failed;
    emit failed(message);
    stop();
}

void RuntimeSupervisor::stop() {
    if(stopping_) return;
    stopping_ = true;
    timer_.stop();
    for(auto* process : {&python_, &cpp_}) {
        if(process->state() != QProcess::NotRunning) {
            process->terminate();
            if(!process->waitForFinished(1500)) {
                process->kill();
                process->waitForFinished(1500);
            }
        }
    }
#ifdef Q_OS_WIN
    windowsAttributes_.reset();
    if(job_) CloseHandle(static_cast<HANDLE>(job_));
    job_ = nullptr;
#endif
}
