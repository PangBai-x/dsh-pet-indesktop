#include "core/Logging.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <cstdio>
#include <cstdlib>

namespace pet {

namespace {
QMutex g_mutex;
QFile *g_file = nullptr;
QString g_path;
QtMessageHandler g_previous = nullptr;
bool g_installed = false;

const char *levelName(QtMsgType type) {
    switch (type) {
    case QtDebugMsg: return "DEBUG";
    case QtInfoMsg: return "INFO";
    case QtWarningMsg: return "WARNING";
    case QtCriticalMsg: return "CRITICAL";
    case QtFatalMsg: return "FATAL";
    }
    return "LOG";
}

void handler(QtMsgType type, const QMessageLogContext &context, const QString &message) {
    const QString line = QStringLiteral("%1 %2  [%3] %4")
                             .arg(QDateTime::currentDateTime().toString(
                                      QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
                                  QString::fromLatin1(levelName(type)),
                                  QString::fromLatin1(context.category ? context.category : "default"),
                                  message);
    {
        QMutexLocker locker(&g_mutex);
        if (g_file != nullptr && g_file->isOpen()) {
            g_file->write(line.toUtf8());
            g_file->write("\n");
            g_file->flush();
        }
    }
    const QByteArray utf8 = line.toUtf8();
    std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
    if (type == QtFatalMsg)
        std::abort();
}

}  // namespace

void installLogging(const QString &dataDir) {
    uninstallLogging();
    QDir dir(dataDir);
    dir.mkpath(QStringLiteral("logs"));
    const QString path = dir.filePath(
        QStringLiteral("pet-cpp-%1.log").arg(QCoreApplication::applicationPid()));
    auto *file = new QFile(path);
    if (file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        g_file = file;
        g_path = path;
    } else {
        std::fprintf(stderr, "[logging] cannot open %s: %s\n", path.toUtf8().constData(),
                     file->errorString().toUtf8().constData());
        delete file;
        g_file = nullptr;
        g_path.clear();
    }
    g_previous = qInstallMessageHandler(handler);
    g_installed = true;
}

void uninstallLogging() {
    if (!g_installed && g_file == nullptr)
        return;
    qInstallMessageHandler(g_previous);
    g_previous = nullptr;
    g_installed = false;
    {
        QMutexLocker locker(&g_mutex);
        if (g_file != nullptr) {
            if (g_file->isOpen())
                g_file->close();
            delete g_file;
            g_file = nullptr;
        }
        g_path.clear();
    }
}

QString logFilePath() {
    QMutexLocker locker(&g_mutex);
    return g_path;
}

}  // namespace pet
