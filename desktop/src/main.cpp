#include "MainWindow.h"
#include "RuntimeSupervisor.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
#include <QWebEngineProfile>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName("EBSD");
    QCoreApplication::setApplicationName("EBSD Studio");
    QCoreApplication::setApplicationVersion(EBSD_APP_VERSION);
    QCommandLineParser parser;
    parser.setApplicationDescription("EBSD Studio — native Qt host with local analysis services");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOptions({
        {{"r", "project-root"}, "Source / installed runtime root", "directory", QCoreApplication::applicationDirPath()},
        {"python", "Backend Python executable", "file"},
        {"cpp-backend", "Native EBSD service executable", "file"},
        {"data-dir", "Local database, profile and log directory", "directory",
            QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)}
    });
    parser.process(app);
    auto root = QDir(parser.value("project-root")).absolutePath();
    if(!parser.isSet("project-root")) {
        QDir candidate(root);
        do {
            if(QFileInfo::exists(candidate.filePath("py_backend/app/desktop.py"))) {
                root = candidate.absolutePath();
                break;
            }
        } while(candidate.cdUp());
    }
    const auto data = QDir(parser.value("data-dir")).absolutePath();
    QDir().mkpath(data);
    QLockFile lock(data + "/desktop.lock");
    lock.setStaleLockTime(0);
    if(!lock.tryLock(0)) {
        QMessageBox::information(nullptr, QStringLiteral("EBSD Studio"),
                                     QStringLiteral("EBSD Studio 已經開啟，請切換到現有的視窗。"));
        return 2;
    }
    const auto python = parser.isSet("python") ? parser.value("python")
        : root + (QFileInfo::exists(root + "/runtime/python/python.exe")
                  ? "/runtime/python/python.exe" : "/py_backend/.venv/Scripts/python.exe");
    const auto cpp = parser.isSet("cpp-backend") ? parser.value("cpp-backend")
        : root + (QFileInfo::exists(root + "/runtime/cpp/ebsd_cpp_backend.exe")
                  ? "/runtime/cpp/ebsd_cpp_backend.exe" : "/cpp_backend/build/windows/Release/ebsd_cpp_backend.exe");
    QWebEngineProfile profile("ebsd-desktop");
    profile.setPersistentStoragePath(data + "/web-profile");
    profile.setCachePath(data + "/web-cache");
    profile.setPersistentCookiesPolicy(QWebEngineProfile::ForcePersistentCookies);
    RuntimeSupervisor runtime({root, QFileInfo(python).absoluteFilePath(), QFileInfo(cpp).absoluteFilePath(), data});
    MainWindow window(runtime, profile);
    window.show();
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &runtime, &RuntimeSupervisor::stop);
    QTimer::singleShot(0, &runtime, &RuntimeSupervisor::start);
    return app.exec();
}
